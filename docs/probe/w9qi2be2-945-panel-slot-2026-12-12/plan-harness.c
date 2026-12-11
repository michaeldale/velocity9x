/* Scratch harness: run v9x_vbios_panel_plan on a dumped ROM with a
 * synthetic EDID whose preferred timing is given as 36 hex digits. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "velocity9x/vbios_panel.h"

static unsigned char rom[65536];
static unsigned char edid[128];

int main(int argc, char **argv)
{
    FILE *f;
    size_t n;
    int i;
    unsigned sum;
    unsigned short code;
    struct v9x_vbios_patch patch;
    char text[128];

    f = fopen(argv[1], "rb");
    n = fread(rom, 1, sizeof(rom), f);
    fclose(f);

    memset(edid, 0, sizeof(edid));
    edid[1] = edid[2] = edid[3] = edid[4] = edid[5] = edid[6] = 0xFF;
    edid[18] = 1;
    edid[19] = 3;
    edid[24] = 0x0A; /* preferred timing mode bit set */
    for (i = 0; i < 18; ++i) {
        char hx[3];
        hx[0] = argv[2][i * 2];
        hx[1] = argv[2][i * 2 + 1];
        hx[2] = 0;
        edid[54 + i] = (unsigned char)strtoul(hx, NULL, 16);
    }
    sum = 0;
    for (i = 0; i < 127; ++i) {
        sum += edid[i];
    }
    edid[127] = (unsigned char)(256u - (sum & 0xFFu));

    code = v9x_vbios_panel_plan(rom, (unsigned short)n, edid, &patch);
    printf("code=%u w=%u h=%u\n", code, patch.width, patch.height);
    if (code == V9X_VBIOS_PANEL_PLANNED || code == V9X_VBIOS_PANEL_BLANK ||
        code == V9X_VBIOS_PANEL_ALREADY) {
        v9x_vbios_panel_format(&patch, text);
        printf("VbiosPanelPatch=%s\n", text);
        if (code == V9X_VBIOS_PANEL_BLANK) {
            v9x_vbios_panel_format_header(&patch, text);
            printf("VbiosPanelHeader=%s\n", text);
        }
    }
    return 0;
}
