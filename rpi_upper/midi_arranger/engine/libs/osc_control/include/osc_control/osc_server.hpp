#pragma once
#include <lo/lo.h>

#include <functional>
#include <string>

#include "osc_control/osc_command.hpp"

namespace arranger::osc_control {

// Serveur OSC/UDP réel (via liblo) : écoute les commandes envoyées par le
// dashboard PySide6 (RPi5 #2) et appelle `handler` pour chacune, une fois
// reconnue par parse_osc_message. Tourne sur son propre thread interne
// (géré par liblo), le handler est donc invoqué depuis ce thread -- à
// l'appelant de synchroniser correctement avec le reste du moteur (ex. file
// d'attente thread-safe vers la boucle temps réel principale).
//
// Contrairement à AlsaSequencerPort (midi_io), ce serveur utilise de l'UDP
// standard et est donc entièrement testable en environnement de CI/sandbox,
// sans matériel particulier -- voir tests/test_osc_server.cpp, qui fait de
// vrais aller-retours réseau en loopback.
class OscServer {
public:
    using CommandHandler = std::function<void(const OscCommand&)>;

    // `port == 0` laisse l'OS choisir un port libre (pratique pour les
    // tests) ; consulter port() ensuite pour connaître le port réellement
    // utilisé.
    //
    // NOTE -- observé pendant le développement : certaines versions de
    // liblo (ex. 0.31 packagée sur Ubuntu 24.04) ne rapportent pas
    // correctement le port réellement assigné par l'OS quand on demande le
    // port "0" (lo_server_thread_get_port renvoie 0 au lieu du port réel,
    // bien que le binding UDP lui-même fonctionne). Préférer un port fixe
    // explicite en production ; nos tests utilisent des ports fixes dédiés
    // pour cette raison plutôt que 0.
    OscServer(int port, CommandHandler handler);
    ~OscServer();

    OscServer(const OscServer&) = delete;
    OscServer& operator=(const OscServer&) = delete;

    [[nodiscard]] int port() const;

private:
    lo_server_thread server_thread_ = nullptr;
    CommandHandler handler_;

    static int generic_handler(const char* path, const char* types, lo_arg** argv, int argc,
                                lo_message message, void* user_data);
};

}  // namespace arranger::osc_control
