// MuseNX2 — SPDX-License-Identifier: MIT
#include "diagnostics/advice.h"

namespace mnx::diag {
namespace {
struct Rule {
    const char* id;
    Status when;
    const char *es, *en;
};
struct Plan {
    const char *id, *es, *en, *wellEs, *wellEn;
    std::vector<Rule> rules;        // the first that is met is the one that is told
    std::vector<const char*> need;  // available, all of them: it is well
};
const std::vector<Plan>& plans() {
    using S = Status;
    static const std::vector<Plan> all{
        {"bluetooth", "Bluetooth", "Bluetooth", "La consola puede crear su propio servidor: prueba a emparejar sin puente.", "The console can make a server of its own: try to pair with no bridge.",
         {{"ble_central", S::Error, "El servicio Bluetooth no se abre. Reinicia la consola; para emparejar, usa un puente.", "The Bluetooth service does not open. Restart the console; to pair, use a bridge."},
          {"ble_peripheral", S::Error, "Esta consola no deja usar la radio como periférico: para emparejar hace falta un puente.", "This console does not let the radio be a peripheral: pairing needs a bridge."},
          {"ble_server", S::Error, "La radio se abre, pero no crea el servidor. Usa un puente: Android, Mac o ESP32-S3.", "The radio opens but makes no server. Use a bridge: Android, a Mac or an ESP32-S3."},
          {"ble_central", S::Unsupported, "Este equipo no tiene esa radio.", "This machine has no such radio."}},
         {"ble_server"}},
        {"wifi", "Wi-Fi", "Wi-Fi", "Conectada.", "Connected.",
         {{"network", S::Error, "El servicio de red no responde. Reinicia la consola.", "The network service does not answer. Restart the console."},
          {"sockets", S::Error, "La red de la aplicación no se ha abierto. Cierra MuseNX2 y vuelve a abrirlo.", "The application's network did not open. Close MuseNX2 and open it again."},
          {"network", S::Pending, "Sin conexión. Las habitaciones funcionan; para hablar con Muse, conéctala en los ajustes de la consola.", "Offline. The rooms work; to talk to Muse, connect it in the console's settings."}},
         {"network"}},
        {"tls", "Conexión segura", "Secure connection", "Cifrado y certificados correctos, y rechaza los falsos.", "Encryption and certificates are right, and it refuses the false ones.",
         {{"clock", S::Error, "La fecha de la consola está mal y los certificados no valen: ponla en hora.", "The console's date is wrong, so no certificate is valid: set it."},
          {"roots", S::Error, "Faltan los certificados raíz: vuelve a copiar MuseNX2.nro.", "The root certificates are missing: copy MuseNX2.nro again."},
          {"tls_check", S::Error, "Se ha aceptado un certificado falso. No uses esta copia de MuseNX2.", "A false certificate was accepted. Do not use this copy of MuseNX2."},
          {"tls_api", S::Error, "No se llega al servidor de Muse de forma segura. Mira si la red pide entrar con una página, o si un filtro la corta.", "Muse's server cannot be reached safely. See whether the network asks to log in with a page, or a filter cuts it."}},
         {"tls_api", "tls_check"}},
        {"audio", "Audio", "Audio", "Suena, y el micrófono oye.", "It sounds, and the microphone hears.",
         {{"audio_out", S::Error, "El altavoz no se ha abierto. Desconecta los auriculares y vuelve a abrir MuseNX2.", "The speaker did not open. Unplug the headphones and open MuseNX2 again."},
          {"microphone", S::Error, "El micrófono ha fallado: desconéctalo y vuelve a conectarlo.", "The microphone failed: unplug it and plug it in again."},
          {"microphone", S::Unsupported, "No hay ningún micrófono. Podrás oír a Muse, pero no hablarle.", "There is no microphone. You can hear Muse, but not talk to it."},
          {"audio_loop", S::Pending, "El micrófono no ha oído el altavoz: normal con auriculares; si no, sube el volumen.", "The microphone did not hear the speaker: as it should be with headphones; if not, turn it up."}},
         {"audio_out", "microphone"}},
        {"video", "Vídeo", "Video", "Los vídeos se decodifican a tiempo.", "The videos are decoded in time.",
         {{"decoder_sw", S::Error, "Ni siquiera FFmpeg ha podido con el vídeo: el archivo está dañado.", "Not even FFmpeg could with the video: its file is broken."},
          {"render", S::Error, "Cada imagen tarda demasiado. En Ajustes › Imagen, elige el perfil de ahorro o un vídeo a la vez.", "Each picture takes too long. In Settings › Picture, choose the saving profile or one video at once."},
          {"decoder_hw", S::Error, "El decodificador de la consola ha fallado y se usa FFmpeg: funciona, y gasta más batería.", "The console's decoder failed and FFmpeg is used: it works, and takes more battery."}},
         {"decoder_sw"}},
        {"storage", "Tarjeta", "Card", "Se lee y se escribe bien.", "It reads and writes well.",
         {{"storage", S::Error, "No se puede escribir en la tarjeta: puede estar llena o protegida.", "The card cannot be written: it may be full or protected."},
          {"card_speed", S::Error, "Lo escrito no es lo leído, o casi no queda sitio. Comprueba la tarjeta en un ordenador.", "What was written is not what was read, or there is hardly any room. Check the card on a computer."},
          {"vault", S::Error, "El almacén de claves no se abre en esta consola: vuelve a emparejar.", "The store of keys does not open on this console: pair again."}},
         {"storage", "card_speed"}},
        {"services", "Servicios", "Services", "Muse responde.", "Muse answers.",
         {{"dns_api", S::Error, "No se encuentra api.muse.ai: revisa la red o el DNS.", "api.muse.ai is not found: check the network or the DNS."},
          {"dns_link", S::Error, "No se encuentra el servidor del enlace de Muse: revisa el DNS o los bloqueadores.", "The server of Muse's link is not found: check the DNS or the blockers."},
          {"tls_link", S::Error, "El servidor del enlace de Muse no responde ahora. Prueba más tarde.", "The server of Muse's link does not answer now. Try later."},
          {"muse_wake", S::Error, "Tu Muse está suspendido y el servicio no deja despertarlo desde la consola. Abre la app Muse en el teléfono.", "Your Muse is suspended, and the service does not let the console wake it. Open the Muse app on the phone."},
          {"link_phase", S::Error, "Muse ya no acepta estas credenciales: empareja otra vez.", "Muse no longer takes these credentials: pair again."},
          {"sdk_token", S::Pending, "Muse está al alcance. Falta el SDK token, en la sección Muse.", "Muse can be reached. The SDK token is missing, in the Muse section."},
          {"pairing", S::Pending, "Muse está al alcance. Falta emparejar, en la sección Muse.", "Muse can be reached. Pairing is left, in the Muse section."}},
         {"tls_api", "tls_link"}},
    };
    return all;
}
}  // namespace

std::vector<Area> areas(const Report& report) {
    std::vector<Area> out;
    for (const Plan& p : plans()) {
        Area a;
        a.id = p.id, a.titleEs = p.es, a.titleEn = p.en;
        a.sayEs = "Sin probar todavía: pulsa A.", a.sayEn = "Not tried yet: press A.";
        const Rule* met = nullptr;
        for (const Rule& r : p.rules)
            if (const Item* i = report.find(r.id); !met && i && i->status == r.when) met = &r;
        bool well = true;
        for (const char* id : p.need) {
            const Item* i = report.find(id);
            well = well && i && i->status == Status::Available;
        }
        if (met && (met->when != Status::Pending || well || a.id == std::string("wifi"))) a.status = met->when, a.sayEs = met->es, a.sayEn = met->en, a.first = met->id;
        else if (well) a.status = Status::Available, a.sayEs = p.wellEs, a.sayEn = p.wellEn, a.first = p.need[0];
        out.push_back(a);
    }
    return out;
}
}  // namespace mnx::diag
