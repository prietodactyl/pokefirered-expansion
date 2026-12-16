#include "global.h"
#include "bg.h"
#include "decompress.h"
#include "event_data.h"
#include "gpu_regs.h"
#include "graphics.h"
#include "international_string_util.h"
#include "main.h"
#include "malloc.h"
#include "menu.h"
#include "overworld.h"
#include "palette.h"
#include "pokedex.h"
#include "pokedex_emerald_area_screen.h"
#include "regions.h"
#include "region_map_emerald.h"
#include "roamer.h"
#include "rtc.h"
#include "sound.h"
#include "string_util.h"
#include "text.h"
#include "text_window.h"
#include "trig.h"
#include "pokedex_emerald_area_region_map.h"
#include "wild_encounter.h"
#include "window.h"
#include "constants/region_map_sections.h"
#include "constants/rgb.h"
#include "constants/songs.h"
#include "config/pokedex_plus_hgss.h"

// There are two types of indicators for the area screen to show where a Pokémon can occur:
// - Area glows, which highlight any of the maps in MAP_GROUP_TOWNS_AND_ROUTES that have the species.
//   These are a tilemap with colored rectangular areas that blends in and out. The positions of the
//   rectangles is determined by the positions of the matching MAPSEC values on the region map layout.
// - Area markers, which highlight any of the maps in MAP_GROUP_DUNGEONS or MAP_GROUP_SPECIAL_AREA that
//   have the species. These are circular sprites that flash twice. The positions of the sprites is
//   determined by the data for the corresponding MAPSEC in gRegionMapEntries.

// Only maps in the following map groups have their encounters considered for the area screen
#define MAP_GROUP_TOWNS_AND_ROUTES MAP_GROUP(MAP_PALLET_TOWN)
#define MAP_GROUP_DUNGEONS MAP_GROUP(MAP_VIRIDIAN_FOREST)
#define MAP_GROUP_SPECIAL_AREA MAP_GROUP(MAP_NAVEL_ROCK_EXTERIOR)

#define AREA_SCREEN_WIDTH 32
#define AREA_SCREEN_HEIGHT 20

#define GLOW_FULL      0xFFFF
#define GLOW_EDGE_R    (1 << 0)
#define GLOW_EDGE_L    (1 << 1)
#define GLOW_EDGE_B    (1 << 2)
#define GLOW_EDGE_T    (1 << 3)
#define GLOW_CORNER_TL (1 << 4)
#define GLOW_CORNER_BL (1 << 5)
#define GLOW_CORNER_TR (1 << 6)
#define GLOW_CORNER_BR (1 << 7)

#define GLOW_PALETTE 10

#define TAG_AREA_MARKER 2
#define TAG_AREA_UNKNOWN 3

#define MAX_AREA_HIGHLIGHTS 64 // Maximum number of rectangular route highlights
#define MAX_AREA_MARKERS 32 // Maximum number of circular spot highlights

#define LABEL_WINDOW_BG 1
#define NUM_LABEL_WINDOWS 3

#define AREA_LIST_WINDOW_BG 0
#define AREA_LIST_VISIBLE_COUNT 12
#define AREA_LIST_WINDOW_ID_UNUSED 0xFF

enum PokedexAreaLabels
{
    DEX_AREA_LABEL_TIME_OF_DAY,
    DEX_AREA_LABEL_AREA_UNKNOWN,
    DEX_AREA_LABEL_LIST_TOGGLE
};

struct OverworldArea
{
    u8 mapGroup;
    u8 mapNum;
    mapsec_u16_t regionMapSectionId;
};

enum AreaEncounterType
{
    AREA_ENC_LAND,
    AREA_ENC_WATER,
    AREA_ENC_FISHING,
    AREA_ENC_ROCK_SMASH,
    AREA_ENC_COUNT
};

enum AreaFishingRod
{
    AREA_FISH_ROD_NONE,
    AREA_FISH_ROD_OLD,
    AREA_FISH_ROD_GOOD,
    AREA_FISH_ROD_SUPER,
};

struct AreaListRow
{
    bool8 isHeader;
    bool8 isSubHeader;
    bool8 isBlank; // <-- nuevo, fila vacía entre GRASS / SURF / FISHING / ROCK
    u8 encounterType;
    u8 rod;
    mapsec_u16_t mapSecId;
    u8 minLevel;
    u8 maxLevel;
    u8 chance;
};

struct
{
    /*0x000*/ void (*callback)(void); // unused
    /*0x004*/ MainCallback prev; // unused
    /*0x008*/ MainCallback next; // unused
    /*0x00C*/ u16 state; // unused
    /*0x00E*/ enum Species species;
    /*0x010*/ struct OverworldArea overworldAreasWithMons[MAX_AREA_HIGHLIGHTS];
    /*0x110*/ u16 numOverworldAreas;
    /*0x112*/ u16 numSpecialAreas;
    /*0x114*/ u16 drawAreaGlowState;
    /*0x116*/ u16 areaGlowTilemap[AREA_SCREEN_WIDTH * AREA_SCREEN_HEIGHT];
    /*0x616*/ u16 markerTimer;
    /*0x618*/ u16 glowTimer;
    /*0x61A*/ u16 areaShadeBldArgLo;
    /*0x61C*/ u16 areaShadeBldArgHi;
    /*0x61E*/ bool8 showingMarkers;
    /*0x61F*/ u8 markerFlashCounter;
    /*0x620*/ struct OverworldArea specialAreas[MAX_AREA_MARKERS];
    /*0x660*/ struct Sprite *areaMarkerSprites[MAX_AREA_MARKERS];
    /*0x6E0*/ u16 numAreaMarkerSprites;
    /*0x6E2*/ u16 alteringCaveCounter;
    /*0x6E4*/ u16 alteringCaveId;
    /*0x6E8*/ u8 *screenSwitchState;
    /*0x6EC*/ struct RegionMap regionMap;
    /*0xF70*/ u8 charBuffer[64];
    /*0xFB0*/ struct Sprite *areaUnknownSprites[3];
    /*0xFBC*/ u8 areaUnknownGraphicsBuffer[0x600];
    /*0xFC0*/ u8 areaScreenLabelIds[NUM_LABEL_WINDOWS];
    /*0xFC8*/ u8 areaState;
    /*0xFC9*/ u8 showingList;
    /*0xFCA*/ u8 listScroll;
    /*0xFCB*/ u8 listCount;
    /*0xFCC*/ u8 listWindowId;
    /*0xFCD*/ bool8 listWindowActive;
    /*0xFCE*/ u8 paddingList[2];
    /*0xFD0*/ struct AreaListRow listRows[(MAX_AREA_HIGHLIGHTS + MAX_AREA_MARKERS) * 3 + 8];
} static EWRAM_DATA *sPokedexAreaScreen = NULL;

EWRAM_DATA u8 gAreaTimeOfDay = 0;

static void FindMapsWithMon(enum Species species);
static void BuildAreaGlowTilemap(void);
static void SetAreaHasMon(u16, u16);
static void SetSpecialMapHasMon(u16, u16);
static mapsec_u16_t GetRegionMapSectionId(u8, u8);
static bool8 MapHasSpecies(const struct WildEncounterTypes *info, enum Species species);
static bool8 MonListHasSpecies(const struct WildPokemonInfo *info, enum Species species, u16 size);
static void DoAreaGlow(void);
static void Task_ShowPokedexAreaScreen(u8 taskId);
static void Task_UpdatePokedexAreaScreen(u8 taskId);
static void CreateAreaMarkerSprites(void);
static void LoadAreaUnknownGraphics(void);
static void CreateAreaUnknownSprites(void);
static void Task_HandlePokedexAreaScreenInput(u8);
static void BuildAreaLocationList(void);
static void ShowAreaLocationList(void);
static void HideAreaLocationList(void);
static void DrawAreaLocationList(void);
static void ResetPokedexAreaMapBg(void);
static void DestroyAreaScreenSprites(void);
static void AddTimeOfDayLabels(void);
static void ShowEncounterInfoLabel(void);
static void ShowAreaUnknownLabel(void);
static void PrintAreaLabelText(const u8 *text, enum PokedexAreaLabels labelId, int textXPos);
static void ClearAreaWindowLabel(enum PokedexAreaLabels labelId);
static void ShowEncounterInfoLabelForList(void);

bool32 ShouldShowAreaUnknownLabel(void);

static const u8 sText_AreaLocationList_Title[] = _("AREA");
static const u8 sText_AreaLocationList_Unknown[] = _("Area Unknown");
static const u8 sText_AreaLocationList_Dash[] = _("-");
static const u8 sText_AreaLocationList_GrassHeader[] = _("GRASS:");
static const u8 sText_AreaLocationList_SurfHeader[] = _("SURF:");
static const u8 sText_AreaLocationList_FishingHeader[] = _("FISHING:");
static const u8 sText_AreaLocationList_RockSmashHeader[] = _("ROCK SMASH:");
static const u8 sText_AreaLocationList_OldRod[] = _("Old Rod");
static const u8 sText_AreaLocationList_GoodRod[] = _("Good Rod");
static const u8 sText_AreaLocationList_SuperRod[] = _("Super Rod");
static const u8 sText_AreaLocationList_Space[] = _(" ");
static const u8 sText_AreaLocationList_Lvl[] = _("Lvl ");
static const u8 sText_AreaLocationList_Percent[] = _("%");

static const u32 sAreaGlow_Pal[] = INCBIN_U32("graphics/pokedex/emerald/area_glow.gbapal");
static const u32 sAreaGlow_Gfx[] = INCBIN_U32("graphics/pokedex/emerald/area_glow.4bpp.smol");

static const u32 sPokedexPlusHGSS_ScreenSelectBarSubmenu_Tilemap[] = INCBIN_U32("graphics/pokedex/hgss/SelectBar.bin.smolTM");
static void LoadHGSSScreenSelectBarSubmenu(void);

static const enum Species sSpeciesHiddenFromAreaScreen[] = { SPECIES_WYNAUT };

// static const mapsec_u16_t sMovingRegionMapSections[3] =
// {
//     MAPSEC_MARINE_CAVE,
//     MAPSEC_UNDERWATER_MARINE_CAVE,
//     MAPSEC_TERRA_CAVE
// };

static const u16 sFeebasData[][3] =
{
    {NUM_SPECIES, MAP_GROUP(MAP_UNDEFINED), MAP_GROUP(MAP_UNDEFINED)}
};

#include "data/pokedex_emerald_area_glow.h"

static const struct PokedexAreaMapTemplate sPokedexAreaMapTemplate =
{
    .bg = 3,
    .offset = 0,
    .mode = 0,
    .unk = 2,
};

static const u8 sAreaMarkerTiles[];
static const struct SpriteSheet sAreaMarkerSpriteSheet =
{
    .data = sAreaMarkerTiles, .size = 0x80, .tag = TAG_AREA_MARKER
};

static const u16 sAreaMarkerPalette[];
static const struct SpritePalette sAreaMarkerSpritePalette =
{
    .data = sAreaMarkerPalette, .tag = TAG_AREA_MARKER
};

static const struct OamData sAreaMarkerOamData =
{
    .shape = SPRITE_SHAPE(16x16),
    .size = SPRITE_SIZE(16x16),
    .priority = 1
};

static const struct SpriteTemplate sAreaMarkerSpriteTemplate =
{
    .tileTag = TAG_AREA_MARKER,
    .paletteTag = TAG_AREA_MARKER,
    .oam = &sAreaMarkerOamData,
    .anims = gDummySpriteAnimTable,
    .images = NULL,
    .affineAnims = gDummySpriteAffineAnimTable,
    .callback = SpriteCallbackDummy
};

static const u16 sAreaMarkerPalette[] = INCBIN_U16("graphics/pokedex/emerald/area_marker.gbapal");
static const u8 sAreaMarkerTiles[] = INCBIN_U8("graphics/pokedex/emerald/area_marker.4bpp");

static const struct SpritePalette sAreaUnknownSpritePalette =
{
    .data = gPokedexAreaScreenAreaUnknown_Pal, .tag = TAG_AREA_UNKNOWN
};

static const struct OamData sAreaUnknownOamData =
{
    .shape = SPRITE_SHAPE(32x32),
    .size = SPRITE_SIZE(32x32),
    .priority = 1
};

static const struct SpriteTemplate sAreaUnknownSpriteTemplate =
{
    .tileTag = TAG_AREA_UNKNOWN,
    .paletteTag = TAG_AREA_UNKNOWN,
    .oam = &sAreaUnknownOamData,
    .anims = gDummySpriteAnimTable,
    .images = NULL,
    .affineAnims = gDummySpriteAffineAnimTable,
    .callback = SpriteCallbackDummy
};

static const u8 sFontColor_AreaInfo[3] = {TEXT_COLOR_TRANSPARENT, TEXT_COLOR_WHITE, 5};
static const struct WindowTemplate sTimeOfDayWindowLabelTemplates[] =
{
    [DEX_AREA_LABEL_TIME_OF_DAY] =
    {
        .bg = LABEL_WINDOW_BG,
        .tilemapLeft = 14,
        .tilemapTop = 18,
        .width = 8,
        .height = 2,
        .paletteNum = 0,
        .baseBlock = 0x16C
    },

    [DEX_AREA_LABEL_AREA_UNKNOWN] =
    {
        .bg = LABEL_WINDOW_BG,
        .tilemapLeft = 4,
        .tilemapTop = 18,
        .width = 10,
        .height = 2,
        .paletteNum = 0,
        .baseBlock = 0x240
    },

    [DEX_AREA_LABEL_LIST_TOGGLE] =
    {
        .bg = LABEL_WINDOW_BG,
        .tilemapLeft = 22,
        .tilemapTop = 18,
        .width = 8,
        .height = 2,
        .paletteNum = 0,
        .baseBlock = 0x2C0
    }
};

static void ResetDrawAreaGlowState(void)
{
    sPokedexAreaScreen->drawAreaGlowState = 0;
}

static bool8 DrawAreaGlow(void)
{
    switch (sPokedexAreaScreen->drawAreaGlowState)
    {
    case 0:
        FindMapsWithMon(sPokedexAreaScreen->species);
        break;
    case 1:
        BuildAreaGlowTilemap();
        break;
    case 2:
        DecompressAndCopyTileDataToVram(2, sAreaGlow_Gfx, 0, 0, 0);
        LoadBgTilemap(2, sPokedexAreaScreen->areaGlowTilemap, sizeof(sPokedexAreaScreen->areaGlowTilemap), 0);
        break;
    case 3:
        if (!FreeTempTileDataBuffersIfPossible())
        {
            CpuCopy32(sAreaGlow_Pal, &gPlttBufferUnfaded[BG_PLTT_ID(GLOW_PALETTE)], sizeof(sAreaGlow_Pal));
            sPokedexAreaScreen->drawAreaGlowState++;
        }
        return TRUE;
    case 4:
        ChangeBgY(2, -BG_SCREEN_SIZE, BG_COORD_SET);
        break;
    default:
        return FALSE;
    }

    sPokedexAreaScreen->drawAreaGlowState++;
    return TRUE;
}

static void FindMapsWithMon(enum Species species)
{
    enum RegionMapType currentRegionMapType;
    u16 i;
    struct Roamer *roamer;

    sPokedexAreaScreen->alteringCaveCounter = 0;
    sPokedexAreaScreen->alteringCaveId = VarGet(VAR_ALTERING_CAVE_WILD_SET);
    if (sPokedexAreaScreen->alteringCaveId >= NUM_ALTERING_CAVE_TABLES)
        sPokedexAreaScreen->alteringCaveId = 0;

    sPokedexAreaScreen->numOverworldAreas = 0;
    sPokedexAreaScreen->numSpecialAreas = 0;

    // Check if this species should be hidden from the area map.
    // This only applies to Wynaut, to hide the encounters on Mirage Island.
    for (i = 0; i < ARRAY_COUNT(sSpeciesHiddenFromAreaScreen); i++)
    {
        if (sSpeciesHiddenFromAreaScreen[i] == species)
            return;
    }

    // Add Pokémon with special encounter circumstances (i.e. not listed
    // in the regular wild encounter table) to the area map.
    // This only applies to Feebas on Route 119, but it was clearly set
    // up to allow handling others.
    for (i = 0; sFeebasData[i][0] != NUM_SPECIES; i++)
    {
        if (species == sFeebasData[i][0])
        {
            switch (sFeebasData[i][1])
            {
            case MAP_GROUP_TOWNS_AND_ROUTES:
                SetAreaHasMon(sFeebasData[i][1], sFeebasData[i][2]);
                break;
            case MAP_GROUP_DUNGEONS:
            case MAP_GROUP_SPECIAL_AREA:
                SetSpecialMapHasMon(sFeebasData[i][1], sFeebasData[i][2]);
                break;
            }
        }
    }

    currentRegionMapType = GetRegionMapType(gMapHeader.regionMapSectionId);
    // Add regular species to the area map
    for (i = 0; gWildMonHeaders[i].mapGroup != MAP_GROUP(MAP_UNDEFINED); i++)
    {
        u32 headerSectionId = Overworld_GetMapHeaderByGroupAndId(gWildMonHeaders[i].mapGroup, gWildMonHeaders[i].mapNum)->regionMapSectionId;

        if (GetRegionMapType(headerSectionId) != currentRegionMapType)
            continue;

        if (MapHasSpecies(&gWildMonHeaders[i].encounterTypes[0][gAreaTimeOfDay], species))
        {
            switch (gWildMonHeaders[i].mapGroup)
            {
            case MAP_GROUP_TOWNS_AND_ROUTES:
                SetAreaHasMon(gWildMonHeaders[i].mapGroup, gWildMonHeaders[i].mapNum);
                break;
            case MAP_GROUP_DUNGEONS:
            case MAP_GROUP_SPECIAL_AREA:
                SetSpecialMapHasMon(gWildMonHeaders[i].mapGroup, gWildMonHeaders[i].mapNum);
                break;
            }
        }
    }

    // Add roamers to the area map
    for (i = 0; i < ROAMER_COUNT; i++)
    {
        roamer = &gSaveBlock1Ptr->roamer[i];
        if (species == roamer->species && roamer->active)
        {
            // This is a roamer's species, show where this roamer is currently
            struct OverworldArea *roamerLocation = &sPokedexAreaScreen->overworldAreasWithMons[sPokedexAreaScreen->numOverworldAreas];
            GetRoamerLocation(i, &roamerLocation->mapGroup, &roamerLocation->mapNum);
            roamerLocation->regionMapSectionId = Overworld_GetMapHeaderByGroupAndId(roamerLocation->mapGroup, roamerLocation->mapNum)->regionMapSectionId;
            sPokedexAreaScreen->numOverworldAreas++;
        }
    }
}

static void SetAreaHasMon(u16 mapGroup, u16 mapNum)
{
    if (sPokedexAreaScreen->numOverworldAreas < MAX_AREA_HIGHLIGHTS)
    {
        sPokedexAreaScreen->overworldAreasWithMons[sPokedexAreaScreen->numOverworldAreas].mapGroup = mapGroup;
        sPokedexAreaScreen->overworldAreasWithMons[sPokedexAreaScreen->numOverworldAreas].mapNum = mapNum;
        sPokedexAreaScreen->overworldAreasWithMons[sPokedexAreaScreen->numOverworldAreas].regionMapSectionId = CorrectSpecialMapSecId(Overworld_GetMapHeaderByGroupAndId(mapGroup, mapNum)->regionMapSectionId);
        sPokedexAreaScreen->numOverworldAreas++;
    }
}

static void SetSpecialMapHasMon(u16 mapGroup, u16 mapNum)
{
    int i;

    if (sPokedexAreaScreen->numSpecialAreas < MAX_AREA_MARKERS)
    {
        mapsec_u16_t regionMapSectionId = GetRegionMapSectionId(mapGroup, mapNum);
        if (regionMapSectionId < MAPSEC_NONE)
        {
            // Deduplicar por mapGroup+mapNum, no solo por mapSec
            for (i = 0; i < sPokedexAreaScreen->numSpecialAreas; i++)
            {
                if (sPokedexAreaScreen->specialAreas[i].mapGroup == mapGroup
                 && sPokedexAreaScreen->specialAreas[i].mapNum == mapNum)
                    return;
            }
            sPokedexAreaScreen->specialAreas[sPokedexAreaScreen->numSpecialAreas].mapGroup = mapGroup;
            sPokedexAreaScreen->specialAreas[sPokedexAreaScreen->numSpecialAreas].mapNum = mapNum;
            sPokedexAreaScreen->specialAreas[sPokedexAreaScreen->numSpecialAreas].regionMapSectionId = regionMapSectionId;
            sPokedexAreaScreen->numSpecialAreas++;
        }
    }
}

static mapsec_u16_t GetRegionMapSectionId(u8 mapGroup, u8 mapNum)
{
    return Overworld_GetMapHeaderByGroupAndId(mapGroup, mapNum)->regionMapSectionId;
}

static bool8 MapHasSpecies(const struct WildEncounterTypes *info, enum Species species)
{
    u32 headerId = GetCurrentMapWildMonHeaderId();
    u8 currentMapGroup = gWildMonHeaders[headerId].mapGroup;
    u8 currentMapNum = gWildMonHeaders[headerId].mapNum;
    // If this is a header for Altering Cave, skip it if it's not the current Altering Cave encounter set
    if (GetRegionMapSectionId(currentMapGroup, currentMapNum) == MAPSEC_ALTERING_CAVE_FRLG)
    {
        sPokedexAreaScreen->alteringCaveCounter++;
        if (sPokedexAreaScreen->alteringCaveCounter != sPokedexAreaScreen->alteringCaveId + 1)
            return FALSE;
    }

    if (MonListHasSpecies(info->landMonsInfo, species, LAND_WILD_COUNT))
        return TRUE;
    if (MonListHasSpecies(info->waterMonsInfo, species, WATER_WILD_COUNT))
        return TRUE;
// When searching the fishing encounters, this incorrectly uses the size of the land encounters.
// As a result it's reading out of bounds of the fishing encounters tables.
#ifdef BUGFIX
    if (MonListHasSpecies(info->fishingMonsInfo, species, FISH_WILD_COUNT))
#else
    if (MonListHasSpecies(info->fishingMonsInfo, species, LAND_WILD_COUNT))
#endif
        return TRUE;
    if (MonListHasSpecies(info->rockSmashMonsInfo, species, ROCK_WILD_COUNT))
        return TRUE;
    return FALSE;
}

static bool8 MonListHasSpecies(const struct WildPokemonInfo *info, enum Species species, u16 size)
{
    u16 i;
    if (info != NULL)
    {
        for (i = 0; i < size; i++)
        {
            if (info->wildPokemon[i].species == species)
                return TRUE;
        }
    }
    return FALSE;
}

static void BuildAreaGlowTilemap(void)
{
    u16 i, y, x, j;

    // Reset tilemap
    for (i = 0; i < ARRAY_COUNT(sPokedexAreaScreen->areaGlowTilemap); i++)
        sPokedexAreaScreen->areaGlowTilemap[i] = 0;

    // For each area with this species, scan the region map layout and find any locations that have a matching mapsec.
    // Add a "full glow" indicator for these matching spaces.
    for (i = 0; i < sPokedexAreaScreen->numOverworldAreas; i++)
    {
        j = 0;
        for (y = 0; y < AREA_SCREEN_HEIGHT; y++)
        {
            for (x = 0; x < AREA_SCREEN_WIDTH; x++)
            {
                if (GetRegionMapSecIdAt(x, y) == sPokedexAreaScreen->overworldAreasWithMons[i].regionMapSectionId)
                    sPokedexAreaScreen->areaGlowTilemap[j] = GLOW_FULL;
                j++;
            }
        }
    }

    // Scan the tilemap. For every "full glow" indicator added above, fill in its edges and corners.
    j = 0;
    for (y = 0; y < AREA_SCREEN_HEIGHT; y++)
    {
        for (x = 0; x < AREA_SCREEN_WIDTH; x++)
        {
            if (sPokedexAreaScreen->areaGlowTilemap[j] == GLOW_FULL)
            {
                // The "tile != GLOW_FULL" check is pointless in all of these conditionals,
                // since there's no harm in OR'ing 0xFFFF with anything else.

                // Edges
                if (x != 0 && sPokedexAreaScreen->areaGlowTilemap[j - 1] != GLOW_FULL)
                    sPokedexAreaScreen->areaGlowTilemap[j - 1] |= GLOW_EDGE_L;
                if (x != AREA_SCREEN_WIDTH - 1 && sPokedexAreaScreen->areaGlowTilemap[j + 1] != GLOW_FULL)
                    sPokedexAreaScreen->areaGlowTilemap[j + 1] |= GLOW_EDGE_R;
                if (y != 0 && sPokedexAreaScreen->areaGlowTilemap[j - AREA_SCREEN_WIDTH] != GLOW_FULL)
                    sPokedexAreaScreen->areaGlowTilemap[j - AREA_SCREEN_WIDTH] |= GLOW_EDGE_T;
                if (y != AREA_SCREEN_HEIGHT - 1 && sPokedexAreaScreen->areaGlowTilemap[j + AREA_SCREEN_WIDTH] != GLOW_FULL)
                    sPokedexAreaScreen->areaGlowTilemap[j + AREA_SCREEN_WIDTH] |= GLOW_EDGE_B;

                // Corners
                if (x != 0 && y != 0 && sPokedexAreaScreen->areaGlowTilemap[j - AREA_SCREEN_WIDTH - 1] != GLOW_FULL)
                    sPokedexAreaScreen->areaGlowTilemap[j - AREA_SCREEN_WIDTH - 1] |= GLOW_CORNER_TL;
                if (x != AREA_SCREEN_WIDTH - 1 && y != 0 && sPokedexAreaScreen->areaGlowTilemap[j - AREA_SCREEN_WIDTH + 1] != GLOW_FULL)
                    sPokedexAreaScreen->areaGlowTilemap[j - AREA_SCREEN_WIDTH + 1] |= GLOW_CORNER_TR;
                if (x != 0 && y != AREA_SCREEN_HEIGHT - 1 && sPokedexAreaScreen->areaGlowTilemap[j + AREA_SCREEN_WIDTH - 1] != GLOW_FULL)
                    sPokedexAreaScreen->areaGlowTilemap[j + AREA_SCREEN_WIDTH - 1] |= GLOW_CORNER_BL;
                if (x != AREA_SCREEN_WIDTH - 1 && y != AREA_SCREEN_HEIGHT - 1 && sPokedexAreaScreen->areaGlowTilemap[j + AREA_SCREEN_WIDTH + 1] != GLOW_FULL)
                    sPokedexAreaScreen->areaGlowTilemap[j + AREA_SCREEN_WIDTH + 1] |= GLOW_CORNER_BR;
            }

            j++;
        }
    }

    // Scan the tilemap again. Replace the "full tile" indicators with the actual tile id,
    // and remove corner flags when they're overlapped by an edge.
    for (i = 0; i < ARRAY_COUNT(sPokedexAreaScreen->areaGlowTilemap); i++)
    {
        if (sPokedexAreaScreen->areaGlowTilemap[i] == GLOW_FULL)
        {
            sPokedexAreaScreen->areaGlowTilemap[i] = GLOW_TILE_FULL;
            sPokedexAreaScreen->areaGlowTilemap[i] |= (GLOW_PALETTE << 12);
        }
        else if (sPokedexAreaScreen->areaGlowTilemap[i])
        {
            // Get rid of overlapping flags.
            // This is pointless, as sAreaGlowTilemapMapping can handle overlaps.
            if (sPokedexAreaScreen->areaGlowTilemap[i] & GLOW_EDGE_L)
                sPokedexAreaScreen->areaGlowTilemap[i] &= ~(GLOW_CORNER_TL | GLOW_CORNER_BL);
            if (sPokedexAreaScreen->areaGlowTilemap[i] & GLOW_EDGE_R)
                sPokedexAreaScreen->areaGlowTilemap[i] &= ~(GLOW_CORNER_TR | GLOW_CORNER_BR);
            if (sPokedexAreaScreen->areaGlowTilemap[i] & GLOW_EDGE_T)
                sPokedexAreaScreen->areaGlowTilemap[i] &= ~(GLOW_CORNER_TR | GLOW_CORNER_TL);
            if (sPokedexAreaScreen->areaGlowTilemap[i] & GLOW_EDGE_B)
                sPokedexAreaScreen->areaGlowTilemap[i] &= ~(GLOW_CORNER_BR | GLOW_CORNER_BL);

            // Assign tile id
            sPokedexAreaScreen->areaGlowTilemap[i] = sAreaGlowTilemapMapping[sPokedexAreaScreen->areaGlowTilemap[i]];
            sPokedexAreaScreen->areaGlowTilemap[i] |= (GLOW_PALETTE << 12);
        }
    }
}

static void StartAreaGlow(void)
{
    if (sPokedexAreaScreen->numSpecialAreas && sPokedexAreaScreen->numOverworldAreas == 0)
        sPokedexAreaScreen->showingMarkers = TRUE;
    else
        sPokedexAreaScreen->showingMarkers = FALSE;

    sPokedexAreaScreen->markerTimer = 0;
    sPokedexAreaScreen->glowTimer = 0;
    sPokedexAreaScreen->areaShadeBldArgLo = 0;
    sPokedexAreaScreen->areaShadeBldArgHi = 64;
    sPokedexAreaScreen->markerFlashCounter = 1;
    SetGpuReg(REG_OFFSET_BLDCNT, BLDCNT_TGT1_BG2 | BLDCNT_EFFECT_BLEND | BLDCNT_TGT2_ALL);
    SetGpuReg(REG_OFFSET_BLDALPHA, BLDALPHA_BLEND(0, 16));
    DoAreaGlow();
}

static void DoAreaGlow(void)
{
    u16 x, y;
    u16 i;

    if (!sPokedexAreaScreen->showingMarkers)
    {
        // Showing area glow
        if (sPokedexAreaScreen->markerTimer == 0)
        {
            sPokedexAreaScreen->glowTimer++;
            if (sPokedexAreaScreen->glowTimer & 1)
                sPokedexAreaScreen->areaShadeBldArgLo = (sPokedexAreaScreen->areaShadeBldArgLo + 4) & 0x7f;
            else
                sPokedexAreaScreen->areaShadeBldArgHi = (sPokedexAreaScreen->areaShadeBldArgHi + 4) & 0x7f;

            x = gSineTable[sPokedexAreaScreen->areaShadeBldArgLo] >> 4;
            y = gSineTable[sPokedexAreaScreen->areaShadeBldArgHi] >> 4;
            SetGpuReg(REG_OFFSET_BLDALPHA, BLDALPHA_BLEND(x, y));
            sPokedexAreaScreen->markerTimer = 0;
            if (sPokedexAreaScreen->glowTimer == 64)
            {
                // Done glowing, reset and try to switch to the special area markers
                sPokedexAreaScreen->glowTimer = 0;
                if (sPokedexAreaScreen->numSpecialAreas != 0)
                    sPokedexAreaScreen->showingMarkers = TRUE;
            }
        }
        else
            sPokedexAreaScreen->markerTimer--;
    }
    else
    {
        // Showing special area markers
        sPokedexAreaScreen->markerTimer++;
        if (sPokedexAreaScreen->markerTimer > 12)
        {
            sPokedexAreaScreen->markerTimer = 0;

            // Flash the marker
            // With a max of 4, the marker will disappear twice
            sPokedexAreaScreen->markerFlashCounter++;
            for (i = 0; i < sPokedexAreaScreen->numSpecialAreas; i++)
                sPokedexAreaScreen->areaMarkerSprites[i]->invisible = sPokedexAreaScreen->markerFlashCounter & 1;

            if (sPokedexAreaScreen->markerFlashCounter > 4)
            {
                // Done flashing, reset and try to switch to the area glow
                sPokedexAreaScreen->markerFlashCounter = 1;
                if (sPokedexAreaScreen->numOverworldAreas != 0)
                    sPokedexAreaScreen->showingMarkers = FALSE;
            }
        }
    }
}

static const u8 *GetTimeOfDayTextWithButton(enum TimeOfDay timeOfDay)
{
    static const u8 gText_Morning[] = _("{DPAD_UPDOWN} Morning");
    static const u8 gText_Day[] = _("{DPAD_UPDOWN} Day");
    static const u8 gText_Evening[] = _("{DPAD_UPDOWN} Evening");
    static const u8 gText_Night[] = _("{DPAD_UPDOWN} Night");

    switch (gAreaTimeOfDay)
    {
    case TIME_MORNING:
        return gText_Morning;
    case TIME_EVENING:
        return gText_Evening;
    case TIME_NIGHT:
        return gText_Night;
    case TIME_DAY:
    default:
        return gText_Day;
    }
}

static const u8 *GetTimeOfDayTextWithButtonList(enum TimeOfDay timeOfDay)
{
    static const u8 gText_Morning[] = _("{DPAD_LEFTRIGHT} Morning");
    static const u8 gText_Day[] = _("{DPAD_LEFTRIGHT} Day");
    static const u8 gText_Evening[] = _("{DPAD_LEFTRIGHT} Evening");
    static const u8 gText_Night[] = _("{DPAD_LEFTRIGHT} Night");

    switch (gAreaTimeOfDay)
    {
    case TIME_MORNING:
        return gText_Morning;
    case TIME_EVENING:
        return gText_Evening;
    case TIME_NIGHT:
        return gText_Night;
    case TIME_DAY:
    default:
        return gText_Day;
    }
}

static void AddTimeOfDayLabels(void)
{
    u32 i;

    // clear the background before adding any more windows
    RemoveAllWindowsOnBg(LABEL_WINDOW_BG);

    for (i = 0; i < NUM_LABEL_WINDOWS; i ++)
    {
        sPokedexAreaScreen->areaScreenLabelIds[i] = AddWindow(&sTimeOfDayWindowLabelTemplates[i]);
        FillWindowPixelBuffer(sPokedexAreaScreen->areaScreenLabelIds[i], PIXEL_FILL(0));
    }
}

static void ShowEncounterInfoLabel(void)
{
    const u8 *gText_TimeOfDay = GetTimeOfDayTextWithButton(gAreaTimeOfDay);
    int stringXPos = GetStringCenterAlignXOffset(FONT_NORMAL, gText_TimeOfDay, 64);

    PrintAreaLabelText(gText_TimeOfDay, DEX_AREA_LABEL_TIME_OF_DAY, stringXPos);
}

static void ShowEncounterInfoLabelForList(void)
{
    const u8 *gText_TimeOfDay = GetTimeOfDayTextWithButtonList(gAreaTimeOfDay);
    int stringXPos = GetStringCenterAlignXOffset(FONT_NORMAL, gText_TimeOfDay, 64);

    PrintAreaLabelText(gText_TimeOfDay, DEX_AREA_LABEL_TIME_OF_DAY, stringXPos);
}

static void ShowListToggleLabel(bool8 showingList)
{
    static const u8 sText_OpenList[] = _("{A_BUTTON} Open List");
    static const u8 sText_OpenMap[] = _("{A_BUTTON} Open Map");
    const u8 *text = showingList ? sText_OpenMap : sText_OpenList;
    int stringXPos = GetStringCenterAlignXOffset(FONT_NORMAL, text, 64);

    PrintAreaLabelText(text, DEX_AREA_LABEL_LIST_TOGGLE, stringXPos);
}

static void ShowAreaUnknownLabel(void)
{
    static const u8 gText_AreaUnknown[] = _("Area Unknown");
    int stringXPos = GetStringCenterAlignXOffset(FONT_NORMAL, gText_AreaUnknown, 80);

    PrintAreaLabelText(gText_AreaUnknown, DEX_AREA_LABEL_AREA_UNKNOWN, stringXPos);
}

static void ClearAreaWindowLabel(enum PokedexAreaLabels labelId)
{
    FillWindowPixelBuffer(sPokedexAreaScreen->areaScreenLabelIds[labelId], PIXEL_FILL(0));
    ClearWindowTilemap(sPokedexAreaScreen->areaScreenLabelIds[labelId]);
    ScheduleBgCopyTilemapToVram(0);
}

static void PrintAreaLabelText(const u8 *text, enum PokedexAreaLabels labelId, int textXPos)
{
    ClearAreaWindowLabel(labelId);

    PutWindowTilemap(sPokedexAreaScreen->areaScreenLabelIds[labelId]);
    FillWindowPixelBuffer(sPokedexAreaScreen->areaScreenLabelIds[labelId], PIXEL_FILL(7));

    AddTextPrinterParameterized4(sPokedexAreaScreen->areaScreenLabelIds[labelId], FONT_NORMAL, textXPos, 0, 0, 0, sFontColor_AreaInfo, TEXT_SKIP_DRAW, text);
    CopyWindowToVram(sPokedexAreaScreen->areaScreenLabelIds[labelId], COPYWIN_FULL);
}

bool32 ShouldShowAreaUnknownLabel(void)
{
    return !sPokedexAreaScreen->numOverworldAreas && !sPokedexAreaScreen->numSpecialAreas;
}

#define tState data[0]

void DisplayPokedexAreaScreen(enum Species species, u8 *screenSwitchState, enum TimeOfDay timeOfDay, enum PokedexAreaScreenState areaState)
{
    u8 taskId;

    sPokedexAreaScreen = AllocZeroed(sizeof(*sPokedexAreaScreen));
    sPokedexAreaScreen->species = species;
    sPokedexAreaScreen->screenSwitchState = screenSwitchState;
    sPokedexAreaScreen->areaState = areaState;
    gAreaTimeOfDay = timeOfDay;
    screenSwitchState[0] = 0;

    if (sPokedexAreaScreen->areaState == DEX_UPDATE_AREA_SCREEN)
        taskId = CreateTask(Task_UpdatePokedexAreaScreen, 0);
    else
        taskId = CreateTask(Task_ShowPokedexAreaScreen, 0);

    gTasks[taskId].tState = 0;
}

static void Task_ShowPokedexAreaScreen(u8 taskId)
{
    switch (gTasks[taskId].tState)
    {
    case 0:
        ResetSpriteData();
        FreeAllSpritePalettes();
        HideBg(3);
        HideBg(2);
        HideBg(0);
        break;
    case 1:
        SetBgAttribute(3, BG_ATTR_CHARBASEINDEX, 3);
        LoadPokedexAreaMapGfx(&sPokedexAreaMapTemplate);
        StringFill(sPokedexAreaScreen->charBuffer, CHAR_SPACE, 16);
        break;
    case 2:
        if (TryShowPokedexAreaMap() == TRUE)
            return;
        PokedexAreaMapChangeBgY(-8);
        break;
    case 3:
        ResetDrawAreaGlowState();
        break;
    case 4:
        if (DrawAreaGlow())
            return;
        break;
    case 5:
        ShowRegionMapForPokedexAreaScreen(&sPokedexAreaScreen->regionMap);
        CreateRegionMapPlayerIcon(1, 1);
        PokedexAreaScreen_UpdateRegionMapVariablesAndVideoRegs(0, -8);
        break;
    case 6:
        CreateAreaMarkerSprites();
        break;
    case 7:
        if(!OW_TIME_OF_DAY_ENCOUNTERS)
            LoadAreaUnknownGraphics();
        break;
    case 8:
        if(!OW_TIME_OF_DAY_ENCOUNTERS)
            CreateAreaUnknownSprites();
        break;
    case 9:
        BeginNormalPaletteFade(PALETTES_ALL & ~(0x14), 0, 16, 0, RGB_BLACK);
        break;
    case 10:
        SetGpuReg(REG_OFFSET_BLDCNT, BLDCNT_TGT1_BG0 | BLDCNT_EFFECT_BLEND | BLDCNT_TGT2_BG0 | BLDCNT_TGT2_ALL);
        StartAreaGlow();
        if (OW_TIME_OF_DAY_ENCOUNTERS)
        {
            AddTimeOfDayLabels();
            ShowEncounterInfoLabel();
			ShowListToggleLabel(FALSE);
            if (ShouldShowAreaUnknownLabel())
                ShowAreaUnknownLabel();
            DoScheduledBgTilemapCopiesToVram();
        }
        if (POKEDEX_PLUS_HGSS)
            LoadHGSSScreenSelectBarSubmenu();
        ShowBg(2);
        ShowBg(3); // TryShowPokedexAreaMap will have done this already
        SetGpuRegBits(REG_OFFSET_DISPCNT, DISPCNT_OBJ_ON);
        break;
    case 11:
        gTasks[taskId].func = Task_HandlePokedexAreaScreenInput;
        gTasks[taskId].tState = 0;
        return;
    }

    gTasks[taskId].tState++;
}

static void Task_UpdatePokedexAreaScreen(u8 taskId)
{
    switch (gTasks[taskId].tState)
    {
    case 0:
        ClearAreaWindowLabel(DEX_AREA_LABEL_TIME_OF_DAY);
        ClearAreaWindowLabel(DEX_AREA_LABEL_AREA_UNKNOWN);
		ClearAreaWindowLabel(DEX_AREA_LABEL_LIST_TOGGLE);
        ResetSpriteData();
        FreeAllSpritePalettes();
        ResetDrawAreaGlowState();
        HideBg(2);
        HideBg(0);
        break;
    case 1:
        SetBgAttribute(3, BG_ATTR_CHARBASEINDEX, 3);
        LoadPokedexAreaMapGfx(&sPokedexAreaMapTemplate);
        PokedexAreaMapChangeBgY(-8);
        StringFill(sPokedexAreaScreen->charBuffer, CHAR_SPACE, 16);
        break;
    case 2:
        if (TryShowPokedexAreaMap() == TRUE)
            return;
        break;
    case 3:
        if (DrawAreaGlow())
            return;
        break;
    case 4:
        ShowRegionMapForPokedexAreaScreen(&sPokedexAreaScreen->regionMap);
        CreateRegionMapPlayerIcon(1, 1);
        PokedexAreaScreen_UpdateRegionMapVariablesAndVideoRegs(0, -8);
        CreateAreaMarkerSprites();
        break;
    case 5:
        SetGpuReg(REG_OFFSET_BLDCNT, BLDCNT_TGT1_BG0 | BLDCNT_EFFECT_BLEND | BLDCNT_TGT2_BG0 | BLDCNT_TGT2_ALL);
        StartAreaGlow();
        AddTimeOfDayLabels();
        ShowEncounterInfoLabel();
		ShowListToggleLabel(FALSE);
        if (ShouldShowAreaUnknownLabel())
            ShowAreaUnknownLabel();
        ShowBg(2);
        ShowBg(3);
        SetGpuRegBits(REG_OFFSET_DISPCNT, DISPCNT_OBJ_ON);
        break;
    case 6:
        gTasks[taskId].func = Task_HandlePokedexAreaScreenInput;
        gTasks[taskId].tState = 0;
        return;
    }

    gTasks[taskId].tState++;
}

static const u8 sFontColor_AreaList[3] = {TEXT_COLOR_TRANSPARENT, TEXT_COLOR_DARK_GRAY, TEXT_COLOR_LIGHT_GRAY};
static struct Sprite *sAreaListPlayerIconSprite = NULL;
static void (*sAreaListPlayerIconCallback)(struct Sprite *) = NULL;

static const u16 sAreaListWindowPalette[16] =
{
    RGB_BLACK,          // 0 - transparente / fondo de letra
    RGB_WHITE,          // 1 - fondo blanco de la ventana (PIXEL_FILL(1))
    RGB_BLACK,          // 2 - letra negra (TEXT_COLOR_DARK_GRAY -> 2)
    RGB(20, 20, 20),   // 3 - sombra gris (TEXT_COLOR_LIGHT_GRAY -> 3)
    RGB_BLACK, RGB_BLACK, RGB_BLACK, RGB_BLACK,
    RGB_BLACK, RGB_BLACK, RGB_BLACK, RGB_BLACK,
    RGB_BLACK, RGB_BLACK, RGB_BLACK, RGB_BLACK,
};

static const struct WindowTemplate sAreaLocationListWindowTemplate =
{
    .bg = AREA_LIST_WINDOW_BG,
    .tilemapLeft = 0,
    .tilemapTop = 2,
    .width = 30,
    .height = 16,
    .paletteNum = 15,
    .baseBlock = 0x000,
};

static const u8 sLandWeights[LAND_WILD_COUNT] = {20,20,10,10,10,10,5,5,4,4,1,1};
static const u8 sWaterWeights[WATER_WILD_COUNT] = {60,30,5,4,1};
static const u8 sRockWeights[ROCK_WILD_COUNT] = {60,30,5,4,1};
static const u8 sFishOldWeights[2] = {70,30};
static const u8 sFishGoodWeights[3] = {60,20,20};
static const u8 sFishSuperWeights[5] = {40,40,15,4,1};

// Devuelve TRUE si el mon está en ese header + tipo (+ caña si es fishing)
// y llena min/max/chance
static bool32 GetMonStatsForHeader(const struct WildEncounterTypes *enc, enum Species species, u8 type, u8 rod, u8 *minLevel, u8 *maxLevel, u8 *chance)
{
    const struct WildPokemonInfo *info = NULL;
    const u8 *weights = NULL;
    u32 start = 0, count = 0, i;
    bool32 found = FALSE;

    if (type == AREA_ENC_LAND)
    {
        info = enc->landMonsInfo;
        weights = sLandWeights; count = LAND_WILD_COUNT;
    }
    else if (type == AREA_ENC_WATER)
    {
        info = enc->waterMonsInfo;
        weights = sWaterWeights; count = WATER_WILD_COUNT;
    }
    else if (type == AREA_ENC_ROCK_SMASH)
    {
        info = enc->rockSmashMonsInfo;
        weights = sRockWeights; count = ROCK_WILD_COUNT;
    }
    else if (type == AREA_ENC_FISHING)
    {
        info = enc->fishingMonsInfo;
        if (rod == AREA_FISH_ROD_OLD) { start = 0; count = 2; weights = sFishOldWeights; }
        else if (rod == AREA_FISH_ROD_GOOD) { start = 2; count = 3; weights = sFishGoodWeights; }
        else if (rod == AREA_FISH_ROD_SUPER) { start = 5; count = 5; weights = sFishSuperWeights; }
        else return FALSE;
    }
    else return FALSE;

    if (info == NULL || info->wildPokemon == NULL)
        return FALSE;

    *minLevel = 100;
    *maxLevel = 0;
    *chance = 0;

    for (i = 0; i < count; i++)
    {
        const struct WildPokemon *mon = &info->wildPokemon[start + i];
        if (mon->species == species)
        {
            found = TRUE;
            if (mon->minLevel < *minLevel) *minLevel = mon->minLevel;
            if (mon->maxLevel > *maxLevel) *maxLevel = mon->maxLevel;
            *chance += weights[i];
        }
    }
    return found;
}

// Agrega un entry deduplicando por mapSec+type+rod.
// Si es el primero del tipo, mete el header. Si es FISHING y el primero de la caña, mete el subheader.
static void TryAddAreaListEntry(u8 type, u8 rod, mapsec_u16_t mapSecId, u8 minLevel, u8 maxLevel, u8 chance, bool8 *hasAnyForType, bool8 *hasAnyForRod)
{
    u16 j;

    // Deduplicar: si ya existe, expandir min/max/chance y no agregar otro
    for (j = 0; j < sPokedexAreaScreen->listCount; j++)
    {
        struct AreaListRow *old = &sPokedexAreaScreen->listRows[j];
        if (!old->isHeader && !old->isSubHeader && !old->isBlank
         && old->encounterType == type && old->rod == rod && old->mapSecId == mapSecId)
        {
            if (minLevel < old->minLevel) old->minLevel = minLevel;
            if (maxLevel > old->maxLevel) old->maxLevel = maxLevel;
            if (chance > old->chance) old->chance = chance;
            return;
        }
    }

    if (!(*hasAnyForType))
    {
        // Renglón en blanco entre categorías, no antes de la primera
        if (sPokedexAreaScreen->listCount > 0)
        {
            sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isHeader = FALSE;
            sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isSubHeader = FALSE;
            sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isBlank = TRUE;
            sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].encounterType = type;
            sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].rod = AREA_FISH_ROD_NONE;
            sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].mapSecId = MAPSEC_NONE;
            sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].minLevel = 0;
            sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].maxLevel = 0;
            sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].chance = 0;
            sPokedexAreaScreen->listCount++;
        }

        sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isHeader = TRUE;
        sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isSubHeader = FALSE;
        sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isBlank = FALSE;
        sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].encounterType = type;
        sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].rod = AREA_FISH_ROD_NONE;
        sPokedexAreaScreen->listCount++;
        *hasAnyForType = TRUE;
    }

    if (type == AREA_ENC_FISHING && hasAnyForRod != NULL && !(*hasAnyForRod))
    {
        sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isHeader = FALSE;
        sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isSubHeader = TRUE;
        sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isBlank = FALSE;
        sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].encounterType = type;
        sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].rod = rod;
        sPokedexAreaScreen->listCount++;
        *hasAnyForRod = TRUE;
    }

    sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isHeader = FALSE;
    sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isSubHeader = FALSE;
    sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].isBlank = FALSE;
    sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].encounterType = type;
    sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].rod = rod;
    sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].mapSecId = mapSecId;
    sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].minLevel = minLevel;
    sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].maxLevel = maxLevel;
    sPokedexAreaScreen->listRows[sPokedexAreaScreen->listCount].chance = chance;
    sPokedexAreaScreen->listCount++;
}

// Recorre una lista de OverworldArea (overworld o special) y agrega los entries que tengan al mon
static void CollectAreaListEntries(struct OverworldArea *areas, u16 count, u8 type, u8 rod, bool8 *hasAnyForType, bool8 *hasAnyForRod)
{
    u16 i, h;
    for (i = 0; i < count; i++)
    {
        for (h = 0; gWildMonHeaders[h].mapGroup != MAP_GROUP(MAP_UNDEFINED); h++)
        {
            if (gWildMonHeaders[h].mapGroup == areas[i].mapGroup
             && gWildMonHeaders[h].mapNum == areas[i].mapNum)
            {
                u8 minL, maxL, chance;
                if (GetMonStatsForHeader(&gWildMonHeaders[h].encounterTypes[0][gAreaTimeOfDay], sPokedexAreaScreen->species, type, rod, &minL, &maxL, &chance))
                {
                    mapsec_u16_t mapSecId = areas[i].regionMapSectionId;
                    if (mapSecId < MAPSEC_NONE)
                        TryAddAreaListEntry(type, rod, mapSecId, minL, maxL, chance, hasAnyForType, hasAnyForRod);
                }
                break;
            }
        }
    }
}

static void BuildAreaLocationList(void)
{
    u8 type;
    sPokedexAreaScreen->listCount = 0;

    for (type = 0; type < AREA_ENC_COUNT; type++)
    {
        bool8 hasAnyForType = FALSE;

        if (type == AREA_ENC_FISHING)
        {
            static const u8 sRods[3] = {AREA_FISH_ROD_OLD, AREA_FISH_ROD_GOOD, AREA_FISH_ROD_SUPER};
            u8 r;
            for (r = 0; r < 3; r++)
            {
                bool8 hasAnyForRod = FALSE;
                CollectAreaListEntries(sPokedexAreaScreen->overworldAreasWithMons, sPokedexAreaScreen->numOverworldAreas, type, sRods[r], &hasAnyForType, &hasAnyForRod);
                CollectAreaListEntries(sPokedexAreaScreen->specialAreas, sPokedexAreaScreen->numSpecialAreas, type, sRods[r], &hasAnyForType, &hasAnyForRod);
            }
        }
        else
        {
            CollectAreaListEntries(sPokedexAreaScreen->overworldAreasWithMons, sPokedexAreaScreen->numOverworldAreas, type, AREA_FISH_ROD_NONE, &hasAnyForType, NULL);
            CollectAreaListEntries(sPokedexAreaScreen->specialAreas, sPokedexAreaScreen->numSpecialAreas, type, AREA_FISH_ROD_NONE, &hasAnyForType, NULL);
        }
    }
    sPokedexAreaScreen->listScroll = 0;
}

static void DrawAreaLocationList(void)
{
    u16 i;
    u8 y;
    const u8 *name;
    const u8 *header;

    if (!sPokedexAreaScreen->listWindowActive)
        return;

    FillWindowPixelBuffer(sPokedexAreaScreen->listWindowId, PIXEL_FILL(1));

    // Sin título AREA, la lista arranca más arriba
    if (sPokedexAreaScreen->listCount == 0)
    {
        AddTextPrinterParameterized4(sPokedexAreaScreen->listWindowId, FONT_NORMAL, 4, 20, 0, 0, sFontColor_AreaList, TEXT_SKIP_DRAW, sText_AreaLocationList_Unknown);
    }
    else
    {
        for (i = 0; i < AREA_LIST_VISIBLE_COUNT; i++)
        {
            if (sPokedexAreaScreen->listScroll + i >= sPokedexAreaScreen->listCount)
                break;

            y = 4 + i * 10;
            struct AreaListRow *row = &sPokedexAreaScreen->listRows[sPokedexAreaScreen->listScroll + i];

            if (row->isBlank)
            {
                // Renglón en blanco entre categorías, no dibuja nada
                // pero sí ocupa su lugar en el scroll
                continue;
            }

            if (row->isHeader)
            {
                // GRASS: / SURF: / FISHING: / ROCK SMASH: - igual que antes
                if (row->encounterType == AREA_ENC_WATER)
                    header = sText_AreaLocationList_SurfHeader;
                else if (row->encounterType == AREA_ENC_FISHING)
                    header = sText_AreaLocationList_FishingHeader;
                else if (row->encounterType == AREA_ENC_ROCK_SMASH)
                    header = sText_AreaLocationList_RockSmashHeader;
                else
                    header = sText_AreaLocationList_GrassHeader;

                AddTextPrinterParameterized4(sPokedexAreaScreen->listWindowId, FONT_NORMAL, 4, y, 0, 0, sFontColor_AreaList, TEXT_SKIP_DRAW, header);
            }
            else if (row->isSubHeader)
            {
                // Old Rod / Good Rod / Super Rod - con indent
                if (row->rod == AREA_FISH_ROD_OLD)
                    header = sText_AreaLocationList_OldRod;
                else if (row->rod == AREA_FISH_ROD_GOOD)
                    header = sText_AreaLocationList_GoodRod;
                else
                    header = sText_AreaLocationList_SuperRod;

                AddTextPrinterParameterized4(sPokedexAreaScreen->listWindowId, FONT_NORMAL, 14, y, 0, 0, sFontColor_AreaList, TEXT_SKIP_DRAW, header);
            }
            else
            {
                // Entry: "- Route 24 - Lvl 5 - 70%" o "- Route 24 - Lvl 5-10 - 40%"
                // Especiales sin stats: solo "- Name"
                if (row->chance == 0 && row->minLevel == 0)
                {
                    name = gRegionMapEntries[row->mapSecId].name;
                    AddTextPrinterParameterized4(sPokedexAreaScreen->listWindowId, FONT_NORMAL, 4, y, 0, 0, sFontColor_AreaList, TEXT_SKIP_DRAW, sText_AreaLocationList_Dash);
                    AddTextPrinterParameterized4(sPokedexAreaScreen->listWindowId, FONT_NORMAL, 14, y, 0, 0, sFontColor_AreaList, TEXT_SKIP_DRAW, name);
                }
                else
                {
                    // Armar string en charBuffer: "- {name} - Lvl X - Y%" / "- {name} - Lvl X-Y - Z%"
                    u8 *buf = sPokedexAreaScreen->charBuffer;
                    StringCopy(buf, sText_AreaLocationList_Dash);
                    StringAppend(buf, sText_AreaLocationList_Space);
                    StringAppend(buf, gRegionMapEntries[row->mapSecId].name);
                    StringAppend(buf, sText_AreaLocationList_Space);
                    StringAppend(buf, sText_AreaLocationList_Dash);
                    StringAppend(buf, sText_AreaLocationList_Space);
                    StringAppend(buf, sText_AreaLocationList_Lvl);
                    ConvertIntToDecimalStringN(gStringVar1, row->minLevel, STR_CONV_MODE_LEFT_ALIGN, 2);
                    StringAppend(buf, gStringVar1);
                    if (row->minLevel != row->maxLevel)
                    {
                        StringAppend(buf, sText_AreaLocationList_Dash);
                        ConvertIntToDecimalStringN(gStringVar1, row->maxLevel, STR_CONV_MODE_LEFT_ALIGN, 2);
                        StringAppend(buf, gStringVar1);
                    }
                    StringAppend(buf, sText_AreaLocationList_Space);
                    StringAppend(buf, sText_AreaLocationList_Dash);
                    StringAppend(buf, sText_AreaLocationList_Space);
                    ConvertIntToDecimalStringN(gStringVar1, row->chance, STR_CONV_MODE_LEFT_ALIGN, 3);
                    StringAppend(buf, gStringVar1);
                    StringAppend(buf, sText_AreaLocationList_Percent);

                    AddTextPrinterParameterized4(sPokedexAreaScreen->listWindowId, FONT_NORMAL, 4, y, 0, 0, sFontColor_AreaList, TEXT_SKIP_DRAW, buf);
                }
            }
        }
    }
    PutWindowTilemap(sPokedexAreaScreen->listWindowId);
    CopyWindowToVram(sPokedexAreaScreen->listWindowId, COPYWIN_FULL);
}

static void ShowAreaLocationList(void)
{
    BuildAreaLocationList();
    // Tapamos mapa + glow
    HideBg(3);
    HideBg(2);

    // Configurar BG0 para ventanas, estaba sin usar en Area
	SetGpuReg(REG_OFFSET_BG0CNT, BGCNT_PRIORITY(1) | BGCNT_CHARBASE(2) | BGCNT_SCREENBASE(15) | BGCNT_16COLOR | BGCNT_TXT256x256);
    SetBgAttribute(AREA_LIST_WINDOW_BG, BG_ATTR_CHARBASEINDEX, 2);
    SetBgAttribute(AREA_LIST_WINDOW_BG, BG_ATTR_MAPBASEINDEX, 31);
    SetBgAttribute(AREA_LIST_WINDOW_BG, BG_ATTR_PALETTEMODE, 0);
    // Paleta de ventanas estándar en la 15, para que 1=blanco, 2=negro
    LoadPalette(sAreaListWindowPalette, BG_PLTT_ID(15), sizeof(sAreaListWindowPalette));

    // Ocultar markers + player icon + Area Unknown (son sprites, no BGs)
    for (u16 i = 0; i < sPokedexAreaScreen->numAreaMarkerSprites; i++)
        if (sPokedexAreaScreen->areaMarkerSprites[i])
            sPokedexAreaScreen->areaMarkerSprites[i]->invisible = TRUE;
    for (u16 i = 0; i < MAX_SPRITES; i++)
    {
        if (gSprites[i].inUse)
            gSprites[i].invisible = TRUE; // en Hide: = FALSE
    }
	// El player icon tiene callback propio que lo vuelve a mostrar,
    // hay que anularlo y guardarlo para restaurarlo en Hide
    for (u16 i = 0; i < MAX_SPRITES; i++)
    {
        if (gSprites[i].inUse && gSprites[i].callback != SpriteCallbackDummy)
        {
            sAreaListPlayerIconSprite = &gSprites[i];
            sAreaListPlayerIconCallback = gSprites[i].callback;
            gSprites[i].callback = SpriteCallbackDummy;
            gSprites[i].invisible = TRUE;
        }
    }
    sPokedexAreaScreen->listWindowId = AddWindow(&sAreaLocationListWindowTemplate);
    sPokedexAreaScreen->listWindowActive = TRUE;
    sPokedexAreaScreen->showingList = TRUE;
    ShowBg(AREA_LIST_WINDOW_BG);
	
	ClearAreaWindowLabel(DEX_AREA_LABEL_AREA_UNKNOWN);
	if (OW_TIME_OF_DAY_ENCOUNTERS)
		ShowEncounterInfoLabelForList();
	ShowListToggleLabel(TRUE);
	
    DrawAreaLocationList();
}

static void HideAreaLocationList(void)
{
    if (sPokedexAreaScreen->listWindowActive)
    {
        ClearWindowTilemap(sPokedexAreaScreen->listWindowId);
        RemoveWindow(sPokedexAreaScreen->listWindowId);
        sPokedexAreaScreen->listWindowActive = FALSE;
        sPokedexAreaScreen->listWindowId = AREA_LIST_WINDOW_ID_UNUSED;
    }
    sPokedexAreaScreen->showingList = FALSE;
	// Volver a mapa: restaurar hora y cartel a Open List
	if (OW_TIME_OF_DAY_ENCOUNTERS)
		ShowEncounterInfoLabel();
	if (ShouldShowAreaUnknownLabel())
		ShowAreaUnknownLabel();
	ShowListToggleLabel(FALSE);
    HideBg(AREA_LIST_WINDOW_BG);

    // Restaurar callback del player icon
    if (sAreaListPlayerIconSprite != NULL && sAreaListPlayerIconCallback != NULL)
    {
        sAreaListPlayerIconSprite->callback = sAreaListPlayerIconCallback;
        sAreaListPlayerIconSprite->invisible = FALSE;
        sAreaListPlayerIconSprite = NULL;
        sAreaListPlayerIconCallback = NULL;
    }
    ShowBg(3);
    ShowBg(2);
	ResetDrawAreaGlowState();
	while (DrawAreaGlow())
		;
    // Restaurar sprites
    for (u16 i = 0; i < sPokedexAreaScreen->numAreaMarkerSprites; i++)
        if (sPokedexAreaScreen->areaMarkerSprites[i])
            sPokedexAreaScreen->areaMarkerSprites[i]->invisible = FALSE;
    for (u16 i = 0; i < MAX_SPRITES; i++)
    {
        if (gSprites[i].inUse)
            gSprites[i].invisible = FALSE;
    }

}

static void Task_HandlePokedexAreaScreenInput(u8 taskId)
{
    if (!sPokedexAreaScreen->showingList)
        DoAreaGlow();
    switch (gTasks[taskId].tState)
    {
    default:
        gTasks[taskId].tState = 0;
        // fall through
    case 0:
        if (gPaletteFade.active)
            return;
        break;
    case 1:
	    if (JOY_NEW(A_BUTTON))
		{
			if (sPokedexAreaScreen->showingList)
			{
				HideAreaLocationList();
				gTasks[taskId].data[1] = 0;
				sPokedexAreaScreen->areaState = DEX_UPDATE_AREA_SCREEN;
				PlaySE(SE_DEX_PAGE);
				break;
			}
			else
			{
				ShowAreaLocationList();
				PlaySE(SE_DEX_PAGE);
				sPokedexAreaScreen->areaState = DEX_SHOW_AREA_SCREEN;
				return;
			}
		}
        else if (sPokedexAreaScreen->showingList)
        {
            // En lista: UP/DOWN scrollean, B vuelve a mapa, LEFT/RIGHT salen
            if (JOY_NEW(DPAD_UP) && sPokedexAreaScreen->listScroll > 0)
            {
                sPokedexAreaScreen->listScroll--;
                DrawAreaLocationList();
                PlaySE(SE_DEX_PAGE);
            }
            else if (JOY_NEW(DPAD_DOWN) && sPokedexAreaScreen->listScroll + AREA_LIST_VISIBLE_COUNT < sPokedexAreaScreen->listCount)
            {
                sPokedexAreaScreen->listScroll++;
                DrawAreaLocationList();
                PlaySE(SE_DEX_PAGE);
            }
            else if (JOY_NEW(B_BUTTON))
            {
                HideAreaLocationList();
				gTasks[taskId].data[1] = 0;
				sPokedexAreaScreen->areaState = DEX_UPDATE_AREA_SCREEN;
				PlaySE(SE_DEX_PAGE);
				break;
            }
            else if ((JOY_NEW(DPAD_LEFT) || (JOY_NEW(L_BUTTON) && gSaveBlock2Ptr->optionsButtonMode == OPTIONS_BUTTON_MODE_LR)) && OW_TIME_OF_DAY_ENCOUNTERS)
			{
				gAreaTimeOfDay = TryDecrementTimeOfDay(gAreaTimeOfDay);
				// Reconstruir lista para la nueva hora
				FindMapsWithMon(sPokedexAreaScreen->species);
				BuildAreaLocationList();
				DrawAreaLocationList();
				ShowEncounterInfoLabelForList();
				PlaySE(SE_DEX_PAGE);
			}
			else if ((JOY_NEW(DPAD_RIGHT) || (JOY_NEW(R_BUTTON) && gSaveBlock2Ptr->optionsButtonMode == OPTIONS_BUTTON_MODE_LR)) && OW_TIME_OF_DAY_ENCOUNTERS)
			{
				gAreaTimeOfDay = TryIncrementTimeOfDay(gAreaTimeOfDay);
				// Reconstruir lista para la nueva hora
				FindMapsWithMon(sPokedexAreaScreen->species);
				BuildAreaLocationList();
				DrawAreaLocationList();
				ShowEncounterInfoLabelForList();
				PlaySE(SE_DEX_PAGE);
			}
            else
            {
                sPokedexAreaScreen->areaState = DEX_SHOW_AREA_SCREEN;
                return;
            }
            // Si salimos (data[1] != 0), dejamos que el case 2 haga el fade
            if (gTasks[taskId].data[1] != 0)
                break;
            sPokedexAreaScreen->areaState = DEX_SHOW_AREA_SCREEN;
            return;
        }
        if (JOY_NEW(B_BUTTON))
        {
            gTasks[taskId].data[1] = 1;
            PlaySE(SE_DEX_PAGE);
        }
        else if (JOY_NEW(DPAD_LEFT) || (JOY_NEW(L_BUTTON) && gSaveBlock2Ptr->optionsButtonMode == OPTIONS_BUTTON_MODE_LR))
        {
            gTasks[taskId].data[1] = 1;
            PlaySE(SE_DEX_PAGE);
        }
        else if (JOY_NEW(DPAD_RIGHT) || (JOY_NEW(R_BUTTON) && gSaveBlock2Ptr->optionsButtonMode == OPTIONS_BUTTON_MODE_LR))
        {
            if (!GetSetPokedexFlag(SpeciesToNationalPokedexNum(sPokedexAreaScreen->species), FLAG_GET_CAUGHT))
            {
                PlaySE(SE_FAILURE);
                return;
            }
            gTasks[taskId].data[1] = 2;
            PlaySE(SE_DEX_PAGE);
        }
        else if (JOY_NEW(DPAD_UP) && OW_TIME_OF_DAY_ENCOUNTERS == TRUE)
        {
            gTasks[taskId].data[1] = 3;
            gAreaTimeOfDay = TryDecrementTimeOfDay(gAreaTimeOfDay);
            sPokedexAreaScreen->areaState = DEX_UPDATE_AREA_SCREEN;
            PlaySE(SE_DEX_PAGE);
        }
        else if (JOY_NEW(DPAD_DOWN) && OW_TIME_OF_DAY_ENCOUNTERS == TRUE)
        {
            gTasks[taskId].data[1] = 3;
            gAreaTimeOfDay = TryIncrementTimeOfDay(gAreaTimeOfDay);
            sPokedexAreaScreen->areaState = DEX_UPDATE_AREA_SCREEN;
            PlaySE(SE_DEX_PAGE);
        }
        else
        {
            // screen needs to fade if its doing anything except updating the area screen
            sPokedexAreaScreen->areaState = DEX_SHOW_AREA_SCREEN;
            return;
        }
        break;
    case 2:
		if (gTasks[taskId].data[1] == 0)
		{
			// Salimos de la lista, no hay que reconstruir nada, el mapa ya está abajo
			// Volver a case 1: tState = 0 porque abajo hace tState++
			gTasks[taskId].tState = 0;
			break;
		}
		if (sPokedexAreaScreen->areaState != DEX_UPDATE_AREA_SCREEN)
			BeginNormalPaletteFade(PALETTES_ALL & ~(0x14), 0, 0, 16, RGB_BLACK);
		break;
    case 3:
        if (gPaletteFade.active)
            return;
        DestroyAreaScreenSprites();
		if (OW_TIME_OF_DAY_ENCOUNTERS)
		{
			ClearAreaWindowLabel(DEX_AREA_LABEL_TIME_OF_DAY);
			ClearAreaWindowLabel(DEX_AREA_LABEL_AREA_UNKNOWN);
			ClearAreaWindowLabel(DEX_AREA_LABEL_LIST_TOGGLE);
			RemoveAllWindowsOnBg(LABEL_WINDOW_BG);
		}

        sPokedexAreaScreen->screenSwitchState[0] = gTasks[taskId].data[1];
        ResetPokedexAreaMapBg();
        DestroyTask(taskId);
        FreePokedexAreaMapBgNum();
		if (sPokedexAreaScreen->showingList)
            HideAreaLocationList();
        FREE_AND_SET_NULL(sPokedexAreaScreen);
        return;
    }

    gTasks[taskId].tState++;
}

static void ResetPokedexAreaMapBg(void)
{
    SetBgAttribute(3, BG_ATTR_CHARBASEINDEX, 0);
    SetBgAttribute(3, BG_ATTR_PALETTEMODE, 0);
}

extern const s8 sAreaMarkers[][4];
extern const u16 sDexAreas_Kanto[55][2];

// Creates the circular sprites to highlight special areas (like caves) where a Pokémon can be found
static void CreateAreaMarkerSprites(void)
{
    u8 spriteId;
    s16 x;
    s16 y;
    s16 i;
    mapsec_u16_t mapSecId;
    s16 numSprites;

    LoadSpriteSheet(&sAreaMarkerSpriteSheet);
    LoadSpritePalette(&sAreaMarkerSpritePalette);
    numSprites = 0;
    for (i = 0; i < sPokedexAreaScreen->numSpecialAreas; i++)
    {
        mapSecId = sPokedexAreaScreen->specialAreas[i].regionMapSectionId;
        x = 8 * (gRegionMapEntries[mapSecId].x + 1) + 4;
        y = 8 * (gRegionMapEntries[mapSecId].y) + 28;
        x += 4 * (gRegionMapEntries[mapSecId].width - 1);
        y += 4 * (gRegionMapEntries[mapSecId].height - 1);
        spriteId = CreateSprite(&sAreaMarkerSpriteTemplate, x, y, 0);
        if (spriteId != MAX_SPRITES)
        {
            gSprites[spriteId].invisible = TRUE;
            sPokedexAreaScreen->areaMarkerSprites[numSprites++] = &gSprites[spriteId];
        }
    }

    sPokedexAreaScreen->numAreaMarkerSprites = numSprites;
}

static void DestroyAreaScreenSprites(void)
{
    u16 i;

    // Destroy area marker sprites
    FreeSpriteTilesByTag(TAG_AREA_MARKER);
    FreeSpritePaletteByTag(TAG_AREA_MARKER);
    for (i = 0; i < sPokedexAreaScreen->numAreaMarkerSprites; i++)
        DestroySprite(sPokedexAreaScreen->areaMarkerSprites[i]);

    if (!OW_TIME_OF_DAY_ENCOUNTERS)
    {
        // Destroy "Area Unknown" sprites
        FreeSpriteTilesByTag(TAG_AREA_UNKNOWN);
        FreeSpritePaletteByTag(TAG_AREA_UNKNOWN);
        for (i = 0; i < ARRAY_COUNT(sPokedexAreaScreen->areaUnknownSprites); i++)
        {
            if (sPokedexAreaScreen->areaUnknownSprites[i])
                DestroySprite(sPokedexAreaScreen->areaUnknownSprites[i]);
        }
    }
}

static void LoadAreaUnknownGraphics(void)
{
    struct SpriteSheet spriteSheet = {
        .data = sPokedexAreaScreen->areaUnknownGraphicsBuffer,
        .size = sizeof(sPokedexAreaScreen->areaUnknownGraphicsBuffer),
        .tag = TAG_AREA_UNKNOWN,
    };
    DecompressDataWithHeaderWram(gPokedexAreaScreenAreaUnknown_Gfx, sPokedexAreaScreen->areaUnknownGraphicsBuffer);
    LoadSpriteSheet(&spriteSheet);
    LoadSpritePalette(&sAreaUnknownSpritePalette);
}

static void CreateAreaUnknownSprites(void)
{
    u16 i;

    if (sPokedexAreaScreen->numOverworldAreas || sPokedexAreaScreen->numSpecialAreas)
    {
        // The current species is present on the map, don't create any "Area Unknown" sprites
        for (i = 0; i < ARRAY_COUNT(sPokedexAreaScreen->areaUnknownSprites); i++)
            sPokedexAreaScreen->areaUnknownSprites[i] = NULL;
    }
    else
    {
        // The current species is absent on the map, try to create "Area Unknown" sprites
        for (i = 0; i < ARRAY_COUNT(sPokedexAreaScreen->areaUnknownSprites); i++)
        {
            u8 spriteId = CreateSprite(&sAreaUnknownSpriteTemplate, i * 32 + 160, 140, 0);
            if (spriteId != MAX_SPRITES)
            {
                gSprites[spriteId].oam.tileNum += i * 16;
                sPokedexAreaScreen->areaUnknownSprites[i] = &gSprites[spriteId];
            }
            else
            {
                // Failed to create sprite
                sPokedexAreaScreen->areaUnknownSprites[i] = NULL;
            }
        }
    }
}

static void LoadHGSSScreenSelectBarSubmenu(void)
{
    CopyToBgTilemapBuffer(1, sPokedexPlusHGSS_ScreenSelectBarSubmenu_Tilemap, 0, 0);
    CopyBgTilemapBufferToVram(1);
}
