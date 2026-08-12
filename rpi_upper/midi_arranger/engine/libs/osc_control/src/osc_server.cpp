#include "osc_control/osc_server.hpp"

#include <stdexcept>
#include <string>

namespace arranger::osc_control {

namespace {
// lo_err_handler est un pointeur de fonction C simple (pas de user_data) --
// thread_local pour rester correct si jamais plusieurs OscServer coexistaient
// un jour sur des threads differents.
thread_local std::string g_last_osc_error;

void capture_liblo_error(int num, const char* msg, const char* path) {
    g_last_osc_error = "liblo #" + std::to_string(num) + ": " + (msg ? msg : "(pas de message)");
    if (path && *path) g_last_osc_error += std::string(" (") + path + ")";
}
}  // namespace

OscServer::OscServer(int port, CommandHandler handler) : handler_(std::move(handler)) {
    const std::string port_str = std::to_string(port);
    g_last_osc_error.clear();
    server_thread_ = lo_server_thread_new(port_str.c_str(), &capture_liblo_error);
    if (!server_thread_) {
        const std::string detail =
            g_last_osc_error.empty() ? "raison inconnue (liblo n'a fourni aucun detail)" : g_last_osc_error;
        throw std::runtime_error("OscServer: échec de création du serveur OSC sur le port " + port_str +
                                  " -- " + detail +
                                  ". Un autre processus (peut-être une instance précédente non arrêtée) "
                                  "utilise-t-il déjà ce port ? Voir 'ss -ulpn | grep " + port_str + "'.");
    }
    // nullptr, nullptr = capture toutes les adresses/tous les types d'argument :
    // c'est parse_osc_message qui filtre/valide, pas liblo.
    lo_server_thread_add_method(server_thread_, nullptr, nullptr, &OscServer::generic_handler, this);
    lo_server_thread_start(server_thread_);
}

OscServer::~OscServer() {
    if (server_thread_) {
        lo_server_thread_stop(server_thread_);
        lo_server_thread_free(server_thread_);
    }
}

int OscServer::port() const { return server_thread_ ? lo_server_thread_get_port(server_thread_) : -1; }

int OscServer::generic_handler(const char* path, const char* types, lo_arg** argv, int argc,
                                lo_message /*message*/, void* user_data) {
    auto* self = static_cast<OscServer*>(user_data);

    std::vector<OscArgument> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        switch (types[i]) {
            case 'f':
                args.push_back(OscArgument{static_cast<double>(argv[i]->f)});
                break;
            case 'i':
                args.push_back(OscArgument{static_cast<double>(argv[i]->i)});
                break;
            case 'd':
                args.push_back(OscArgument{argv[i]->d});
                break;
            case 's':
                args.push_back(OscArgument{std::string(&argv[i]->s)});
                break;
            default:
                // Type non géré (blob, timetag...) : argument imparsable, la
                // commande sera rejetée par parse_osc_message (nombre/valeurs
                // ne correspondront à aucune signature attendue).
                args.push_back(OscArgument{std::string()});
                break;
        }
    }

    if (auto command = parse_osc_message(path, args)) {
        self->handler_(*command);
    }

    return 0;  // message géré : liblo n'essaiera pas d'autres handlers
}

}  // namespace arranger::osc_control
