#pragma once
#include <lo/lo.h>

#include <string>

namespace arranger::osc_control {

// Envoie l'état courant du moteur vers le dashboard PySide6 (RPi5 #2), pour
// que l'écran reste synchronisé (mesure/accord courant, style actif...) --
// voir docs/architecture/. Adresses émises :
//   /arrangeur/status/transport_state   <string>   (ex. "main", "fill"...)
//   /arrangeur/status/chord             <string>   (ex. "Dm7/G")
//   /arrangeur/status/tempo             <float>    (tempo en cours de lecture, envoye en boucle pendant que l'arrangeur joue)
//   /arrangeur/status/style_tempo       <float>    (tempo de l'arrangeur HORS lecture : tempo par defaut du style
//                                                   apres une selection de style -- adresse distincte de /tempo pour
//                                                   ne jamais ecraser l'afficheur du metronome cote dashboard)
//   /arrangeur/status/instrument        <string name> <int enabled>
//   /arrangeur/status/beat              <int>      (0-based, temps courant dans la mesure)
class OscStatusSender {
public:
    OscStatusSender(const std::string& host, int port);
    ~OscStatusSender();

    OscStatusSender(const OscStatusSender&) = delete;
    OscStatusSender& operator=(const OscStatusSender&) = delete;

    void send_transport_state(const std::string& state_name);
    void send_current_chord(const std::string& chord_symbol);
    void send_tempo(double bpm);
    void send_style_tempo(double bpm);
    void send_instrument_enabled(const std::string& instrument_name, bool enabled);
    void send_current_beat(int beat_index);

private:
    lo_address address_ = nullptr;
};

}  // namespace arranger::osc_control
