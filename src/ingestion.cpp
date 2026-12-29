#include "ingestion.hpp"
#include "decoder.hpp"
#include "store.hpp"

std::size_t ingest_frame(Store& store,const json& frame) {
    if (!frame.is_object() || !frame.contains("object") || !frame["object"].is_object()) return 0;
    std::string eui;
    if (frame.contains("deviceInfo") && frame["deviceInfo"].is_object())
        eui=frame["deviceInfo"].value("devEui",std::string());
    if (eui.empty()) eui=frame.value("devEui",std::string());
    if (eui.empty()) return 0;
    eui=normalize_eui(eui);
    return store.lorawan_measurements().record_measurements(eui,utc_now(),[&](const json& mappings) {
        return decode_object(frame["object"],mappings);
    });
}
