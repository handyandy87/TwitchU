#include "ConsoleLanguage.h"

#include <coreinit/mcp.h>
#include <coreinit/userconfig.h>
#include <cstdio>
#include <cstring>

namespace TwitchTV {

ConsoleLanguage readConsoleLanguage()
{
    ConsoleLanguage console;

    // cafe.language by the console's own numbering, 11 being Traditional Chinese.
    static const char* const kLanguages[] = { "ja", "en", "fr", "de", "it", "es", "zh", "ko", "nl", "pt", "ru", "zh" };
    UCHandle user = UCOpen();
    if (user >= 0) {
        uint32_t language = 0;
        UCSysConfig key;
        memset(&key, 0, sizeof(key));
        snprintf(key.name, sizeof(key.name), "%s", "cafe.language");
        key.access = 0x777;
        key.dataType = UC_DATATYPE_UNSIGNED_INT;
        key.dataSize = sizeof(language);
        key.data = &language;
        if (UCReadSysConfig(user, 1, &key) == UC_ERROR_OK && key.error == UC_ERROR_OK && language < sizeof(kLanguages) / sizeof(kLanguages[0]))
            console.language = kLanguages[language];
        UCClose(user);
    }

    int mcp = MCP_Open();
    if (mcp >= 0) {
        alignas(0x40) MCPSysProdSettings product;
        memset(&product, 0, sizeof(product));
        if (MCP_GetSysProdSettings(mcp, &product) == 0) {
            if (product.product_area == MCP_REGION_USA)
                console.region = "US";
            else if (product.product_area == MCP_REGION_EUROPE)
                console.region = "EU";
            else if (product.product_area == MCP_REGION_JAPAN)
                console.region = "JP";
        }
        MCP_Close(mcp);
    }
    return console;
}

} // namespace TwitchTV
