#include "style_library/midi_file.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace arranger::style_library {

namespace {

std::uint32_t read_u32(std::istream& in) {
    unsigned char b[4];
    in.read(reinterpret_cast<char*>(b), 4);
    if (!in) throw std::runtime_error("MidiFile: fin de fichier inattendue (u32)");
    return (static_cast<std::uint32_t>(b[0]) << 24) | (static_cast<std::uint32_t>(b[1]) << 16) |
           (static_cast<std::uint32_t>(b[2]) << 8) | static_cast<std::uint32_t>(b[3]);
}

std::uint16_t read_u16(std::istream& in) {
    unsigned char b[2];
    in.read(reinterpret_cast<char*>(b), 2);
    if (!in) throw std::runtime_error("MidiFile: fin de fichier inattendue (u16)");
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(b[0]) << 8) | b[1]);
}

std::uint8_t read_u8(std::istream& in) {
    char c;
    in.read(&c, 1);
    if (!in) throw std::runtime_error("MidiFile: fin de fichier inattendue (u8)");
    return static_cast<std::uint8_t>(c);
}

// Variable Length Quantity, format standard des deltas-temps SMF.
std::uint32_t read_vlq(std::istream& in) {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
        std::uint8_t byte = read_u8(in);
        value = (value << 7) | (byte & 0x7F);
        if ((byte & 0x80) == 0) return value;
    }
    throw std::runtime_error("MidiFile: VLQ invalide (plus de 4 octets)");
}

void write_u32(std::ostream& out, std::uint32_t v) {
    char b[4] = {static_cast<char>((v >> 24) & 0xFF), static_cast<char>((v >> 16) & 0xFF),
                 static_cast<char>((v >> 8) & 0xFF), static_cast<char>(v & 0xFF)};
    out.write(b, 4);
}

void write_u16(std::ostream& out, std::uint16_t v) {
    char b[2] = {static_cast<char>((v >> 8) & 0xFF), static_cast<char>(v & 0xFF)};
    out.write(b, 2);
}

void write_vlq(std::ostream& out, std::uint32_t value) {
    unsigned char buffer[4];
    int count = 0;
    buffer[count++] = static_cast<unsigned char>(value & 0x7F);
    value >>= 7;
    while (value > 0) {
        buffer[count++] = static_cast<unsigned char>((value & 0x7F) | 0x80);
        value >>= 7;
    }
    for (int i = count - 1; i >= 0; --i) out.put(static_cast<char>(buffer[i]));
}

}  // namespace

MidiFile MidiFile::read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("MidiFile::read: impossible d'ouvrir " + path);

    char magic[4];
    in.read(magic, 4);
    if (!in || std::string(magic, 4) != "MThd") {
        throw std::runtime_error("MidiFile::read: en-tête MThd manquant dans " + path);
    }
    std::uint32_t header_len = read_u32(in);
    if (header_len != 6) {
        throw std::runtime_error("MidiFile::read: longueur d'en-tête inattendue dans " + path);
    }
    std::uint16_t format = read_u16(in);
    (void)format;  // formats 0 et 1 supportés indifféremment (on lit toutes les pistes)
    std::uint16_t num_tracks = read_u16(in);
    std::uint16_t division = read_u16(in);
    if (division & 0x8000) {
        throw std::runtime_error(
            "MidiFile::read: format SMPTE non supporté (seul le \"ticks par noire\" l'est) : " + path);
    }

    MidiFile file;
    file.ticks_per_quarter_note = division;
    file.tracks.resize(num_tracks);

    for (std::uint16_t t = 0; t < num_tracks; ++t) {
        char track_magic[4];
        in.read(track_magic, 4);
        if (!in || std::string(track_magic, 4) != "MTrk") {
            throw std::runtime_error("MidiFile::read: bloc MTrk manquant dans " + path);
        }
        std::uint32_t track_len = read_u32(in);
        std::streampos track_end = in.tellg() + static_cast<std::streamoff>(track_len);

        std::uint32_t tick = 0;
        std::uint8_t running_status = 0;
        // Pile des Note On en attente d'un Note Off correspondant, indexée
        // par (canal, note) -- gère les notes qui se chevauchent normalement.
        std::map<std::pair<std::uint8_t, std::uint8_t>, std::pair<std::uint32_t, std::uint8_t>>
            pending_notes;  // (channel,note) -> (tick_on, velocity)

        while (in.tellg() < track_end) {
            tick += read_vlq(in);
            std::uint8_t status_byte = read_u8(in);

            if (status_byte < 0x80) {
                // Running status : cet octet est en fait le premier data byte.
                in.unget();
                status_byte = running_status;
            } else {
                running_status = status_byte;
            }

            const std::uint8_t event_type = status_byte & 0xF0;
            const std::uint8_t channel = status_byte & 0x0F;

            if (status_byte == 0xFF) {
                // Meta event : type + longueur + données.
                std::uint8_t meta_type = read_u8(in);
                std::uint32_t len = read_vlq(in);
                if (meta_type == 0x2F) {
                    // End of Track : sa position (avant même la lecture de ses
                    // données, qui sont vides) donne la longueur réelle de la piste.
                    file.tracks[t].length_ticks = tick;
                }
                in.seekg(static_cast<std::streamoff>(len), std::ios::cur);
                continue;
            }
            if (status_byte == 0xF0 || status_byte == 0xF7) {
                // SysEx : longueur + données, ignoré.
                std::uint32_t len = read_vlq(in);
                in.seekg(static_cast<std::streamoff>(len), std::ios::cur);
                continue;
            }

            if (event_type == 0x90 || event_type == 0x80) {
                std::uint8_t note = read_u8(in);
                std::uint8_t velocity = read_u8(in);
                const bool is_note_on = (event_type == 0x90) && (velocity > 0);

                auto key = std::make_pair(channel, note);
                if (is_note_on) {
                    pending_notes[key] = {tick, velocity};
                } else {
                    auto it = pending_notes.find(key);
                    if (it != pending_notes.end()) {
                        MidiNoteEvent ev;
                        ev.tick_on = it->second.first;
                        ev.tick_off = tick;
                        ev.channel = channel;
                        ev.note = note;
                        ev.velocity = it->second.second;
                        file.tracks[t].notes.push_back(ev);
                        pending_notes.erase(it);
                    }
                    // Note Off sans Note On correspondant : ignoré silencieusement
                    // (fichier malformé ou note déjà fermée).
                }
            } else if (event_type == 0xA0 || event_type == 0xB0 || event_type == 0xE0) {
                read_u8(in);
                read_u8(in);  // 2 data bytes, ignorés (aftertouch, CC, pitch bend)
            } else if (event_type == 0xC0 || event_type == 0xD0) {
                read_u8(in);  // 1 data byte (program change, channel pressure)
            } else {
                throw std::runtime_error("MidiFile::read: statut d'événement inconnu dans " + path);
            }
        }

        std::sort(file.tracks[t].notes.begin(), file.tracks[t].notes.end(),
                  [](const MidiNoteEvent& a, const MidiNoteEvent& b) { return a.tick_on < b.tick_on; });
    }

    return file;
}

void MidiFile::write(const std::string& path) const {
    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("MidiFile::write: impossible de créer " + path);

    out.write("MThd", 4);
    write_u32(out, 6);
    write_u16(out, 1);  // format 1 : plusieurs pistes synchronisées
    write_u16(out, static_cast<std::uint16_t>(tracks.size()));
    write_u16(out, ticks_per_quarter_note);

    for (const auto& track : tracks) {
        // On sérialise chaque piste en construisant d'abord son contenu dans
        // un buffer, pour pouvoir écrire sa longueur exacte avant les données.
        std::ostringstream buffer(std::ios::binary);

        struct FlatEvent {
            std::uint32_t tick;
            bool is_on;
            std::uint8_t channel;
            std::uint8_t note;
            std::uint8_t velocity;
        };
        std::vector<FlatEvent> flat;
        flat.reserve(track.notes.size() * 2);
        for (const auto& n : track.notes) {
            flat.push_back({n.tick_on, true, n.channel, n.note, n.velocity});
            flat.push_back({n.tick_off, false, n.channel, n.note, 0});
        }
        std::stable_sort(flat.begin(), flat.end(), [](const FlatEvent& a, const FlatEvent& b) {
            return a.tick < b.tick;
        });

        std::uint32_t last_tick = 0;
        for (const auto& ev : flat) {
            write_vlq(buffer, ev.tick - last_tick);
            last_tick = ev.tick;
            const std::uint8_t status =
                static_cast<std::uint8_t>((ev.is_on ? 0x90 : 0x80) | (ev.channel & 0x0F));
            buffer.put(static_cast<char>(status));
            buffer.put(static_cast<char>(ev.note));
            buffer.put(static_cast<char>(ev.velocity));
        }
        // End of Track meta-event : respecte track.length_ticks si renseigné
        // (silence de fin explicite), sinon retombe sur le tick du dernier
        // événement (comportement précédent).
        const std::uint32_t end_tick = std::max(track.length_ticks, last_tick);
        write_vlq(buffer, end_tick - last_tick);
        buffer.put(static_cast<char>(0xFF));
        buffer.put(0x2F);
        buffer.put(0x00);

        const std::string track_data = buffer.str();
        out.write("MTrk", 4);
        write_u32(out, static_cast<std::uint32_t>(track_data.size()));
        out.write(track_data.data(), static_cast<std::streamsize>(track_data.size()));
    }
}

}  // namespace arranger::style_library
