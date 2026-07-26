#include <3ds.h>
#include <3ds/services/httpc.h>
#include <3ds/services/am.h>
#include <3ds/services/soc.h>
#include <3ds/util/utf.h>
#include <citro2d.h>
#include <citro3d.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <dirent.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/statvfs.h>
#include <sys/stat.h>
#include <signal.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

// --- Identite de l'application ---
#define APP_NAME "Horizion CTR"
#define APP_VERSION "0.0.2 alpha"

// --- Applications "fixes" (toujours presentes) ---
// 0 = Cartouche, 1 = Navigateur, 2 = FBI, 3 = Homebrew Launcher, 4 = Youtube
#define NB_JEUX_FIXES 5
#define MAX_APPS_AUTO 8
#define NB_JEUX_TOTAL_MAX (NB_JEUX_FIXES + MAX_APPS_AUTO)

#define NB_RONDS_BAS 6
#define QUALITE_CERCLE 60
#define APP_DOSSIER "sdmc:/3ds/horizon-ctr"
#define CONFIG_PATH "sdmc:/3ds/horizon-ctr/config.json"
#define CRASH_DOSSIER "sdmc:/3ds/horizon-ctr/crash"
#define FBI_MAX_ENTREES 128
#define FBI_MAX_NOM 96
#define NB_PHOTOS_DEMO 9
#define NB_THEMES 2

#define YT_URL_MAX 256
#define YT_HISTORIQUE_MAX 8
#define YT_DEFAULT_URL "https://www.bitview.net"
#define YT_DEFAULT_LABEL "YTB"

typedef enum { FOCUS_HAUT, FOCUS_BAS, FOCUS_PROFIL } ModeSelection;
typedef struct { u32 bg_top; u32 bg_bottom; u32 text_main; u32 card_bg; u32 rond_gris; } ThemeCouleurs;
ThemeCouleurs themeSombre;

static const char* nomsThemeFr[NB_THEMES] = { "CLAIR", "SOMBRE" };
static const char* nomsThemeEn[NB_THEMES] = { "LIGHT", "DARK" };

typedef struct {
    char username[32];
    bool dark_mode;
    bool is_french;
    int langue_variante;
    int icon_color_index;
    bool privacy_accepted;
    int theme_index;
    char config_version[16];
} ConfigApp;

const char* nomsApplications[NB_JEUX_FIXES] = { NULL, "Navigateur Internet", "FBI (Gestionnaire de fichiers)", "Homebrew Launcher", "Youtube" };

typedef struct {
    u16 description_courte[0x40];
    u16 description_longue[0x80];
    u16 editeur[0x40];
} SMDH_Titre;

typedef struct {
    u32 magic;
    u16 version;
    u16 reserve1;
    SMDH_Titre titres[16];
    u8 notes_age[16];
    u32 verrou_region;
    u32 matchmaker_id;
    u64 matchmaker_bit_id;
    u32 flags;
    u16 eula_version;
    u16 reserve2;
    float animation_banniere_frame;
    u32 cec_id;
    u8 reserve3[8];
    u8 icone_petite[0x480];
    u8 icone_grande[0x1200];
} SMDH;

typedef struct {
    u64 titleId;
    char nom[64];
    C3D_Tex iconeTex;
    Tex3DS_SubTexture iconeSubtex;
    C2D_Image iconeImage;
    bool iconeChargee;
} AppInfo;
static AppInfo appsAuto[MAX_APPS_AUTO];
static int nbAppsAuto = 0;

static bool cartInsereActuel = false;
static bool cartInserePrecedent = false;
static u64 cartTitleIdActuel = 0;
static char cartNomAffiche[64] = "";
static C3D_Tex cartIconeTex;
static Tex3DS_SubTexture cartIconeSubtex;
static C2D_Image cartIconeImage;
static bool cartIconeChargee = false;
static int cartVerifCompteur = 30;

// --- Etat de l'ecran Youtube (fonctionne uniquement via saisie d'URL) ---
static char ytUrlActuelle[YT_URL_MAX] = "";
static char ytHistorique[YT_HISTORIQUE_MAX][YT_URL_MAX];
static int ytHistoriqueNb = 0;
static bool ytUrlValide = false;
static bool ytLectureEnCours = false;
static u32 ytDernierStatutHttp = 0;
static char ytTitrePage[96] = "";

static void copierChaineSure(char* dest, size_t destSize, const char* src) {
    if (destSize == 0) return;
    snprintf(dest, destSize, "%s", src);
}

void dessinerCercleParametrique(float xc, float yc, float r, u32 couleur, float z) {
    float anglePas = 2.0f * M_PI / QUALITE_CERCLE;
    for (int i = 0; i < QUALITE_CERCLE; i++) {
        float angle1 = i * anglePas; float angle2 = (i + 1) * anglePas;
        float x1 = xc + r * cosf(angle1); float y1 = yc + r * sinf(angle1);
        float x2 = xc + r * cosf(angle2); float y2 = yc + r * sinf(angle2);
        C2D_DrawTriangle(xc, yc, couleur, x1, y1, couleur, x2, y2, couleur, z);
    }
}

void dessinerRectArrondi(float x, float y, float w, float h, float r, float z, u32 couleur) {
    if (r > w / 2.0f) r = w / 2.0f;
    if (r > h / 2.0f) r = h / 2.0f;
    C2D_DrawRectSolid(x + r, y, z, w - 2.0f * r, h, couleur);
    C2D_DrawRectSolid(x, y + r, z, w, h - 2.0f * r, couleur);
    dessinerCercleParametrique(x + r, y + r, r, couleur, z);
    dessinerCercleParametrique(x + w - r, y + r, r, couleur, z);
    dessinerCercleParametrique(x + r, y + h - r, r, couleur, z);
    dessinerCercleParametrique(x + w - r, y + h - r, r, couleur, z);
}

// Contour arrondi (anneau) autour d'un rectangle -- utilise pour les bordures
// colorees façon tuiles Switch (rectangle exterieur colore + rectangle
// interieur de la couleur de fond, legerement plus petit).
void dessinerContourArrondi(float x, float y, float w, float h, float r, float epaisseur, float z, u32 couleurContour, u32 couleurInterieure) {
    dessinerRectArrondi(x, y, w, h, r, z, couleurContour);
    dessinerRectArrondi(x + epaisseur, y + epaisseur, w - epaisseur * 2.0f, h - epaisseur * 2.0f, r - epaisseur, z + 0.01f, couleurInterieure);
}

void dessinerMasqueCoin(float cornerX, float cornerY, float centerX, float centerY, float r, float angleDebut, float angleFin, float z, u32 couleur) {
    int etapes = QUALITE_CERCLE / 4;
    float pas = (angleFin - angleDebut) / etapes;
    for (int i = 0; i < etapes; i++) {
        float a1 = angleDebut + i * pas; float a2 = angleDebut + (i + 1) * pas;
        float x1 = centerX + r * cosf(a1); float y1 = centerY + r * sinf(a1);
        float x2 = centerX + r * cosf(a2); float y2 = centerY + r * sinf(a2);
        C2D_DrawTriangle(cornerX, cornerY, couleur, x1, y1, couleur, x2, y2, couleur, z);
    }
}

void dessinerMasqueCoinsArrondis(float x, float y, float w, float h, float r, float z, u32 couleurFond) {
    if (r > w / 2.0f) r = w / 2.0f;
    if (r > h / 2.0f) r = h / 2.0f;
    dessinerMasqueCoin(x, y, x + r, y + r, r, (float)M_PI, 1.5f * (float)M_PI, z, couleurFond);
    dessinerMasqueCoin(x + w, y, x + w - r, y + r, r, 1.5f * (float)M_PI, 2.0f * (float)M_PI, z, couleurFond);
    dessinerMasqueCoin(x + w, y + h, x + w - r, y + h - r, r, 0.0f, 0.5f * (float)M_PI, z, couleurFond);
    dessinerMasqueCoin(x, y + h, x + r, y + h - r, r, 0.5f * (float)M_PI, (float)M_PI, z, couleurFond);
}

void dessinerMasqueCoinArrondi(float coinX, float coinY, float centreX, float centreY, float r, float angleDebutDeg, float angleFinDeg, u32 couleur, float z) {
    const int segments = 14;
    float a0 = angleDebutDeg * (float)M_PI / 180.0f;
    float a1 = angleFinDeg * (float)M_PI / 180.0f;
    float prevX = centreX + r * cosf(a0), prevY = centreY + r * sinf(a0);
    for (int i = 1; i <= segments; i++) {
        float t = a0 + (a1 - a0) * ((float)i / (float)segments);
        float curX = centreX + r * cosf(t), curY = centreY + r * sinf(t);
        C2D_DrawTriangle(coinX, coinY, couleur, prevX, prevY, couleur, curX, curY, couleur, z);
        prevX = curX; prevY = curY;
    }
}

void arrondirCoinsImage(float x, float y, float taille, float r, u32 couleurArriere, float z) {
    dessinerMasqueCoinArrondi(x, y, x + r, y + r, r, 180.0f, 270.0f, couleurArriere, z);
    dessinerMasqueCoinArrondi(x + taille, y, x + taille - r, y + r, r, 270.0f, 360.0f, couleurArriere, z);
    dessinerMasqueCoinArrondi(x + taille, y + taille, x + taille - r, y + taille - r, r, 0.0f, 90.0f, couleurArriere, z);
    dessinerMasqueCoinArrondi(x, y + taille, x + r, y + taille - r, r, 90.0f, 180.0f, couleurArriere, z);
}

void dessinerIconePaysage(float x, float y, float w, float h, u32 couleurMontagne) {
    float cx = x + w * 0.72f, cy = y + h * 0.28f, cr = h * 0.14f;
    dessinerCercleParametrique(cx, cy, cr, C2D_Color32(0xFF, 0xD5, 0x4F, 0xFF), 0.52f);
    C2D_DrawTriangle(x + w * 0.05f, y + h * 0.85f, couleurMontagne, x + w * 0.35f, y + h * 0.40f, couleurMontagne, x + w * 0.62f, y + h * 0.85f, couleurMontagne, 0.53f);
    C2D_DrawTriangle(x + w * 0.40f, y + h * 0.85f, couleurMontagne, x + w * 0.68f, y + h * 0.50f, couleurMontagne, x + w * 0.95f, y + h * 0.85f, couleurMontagne, 0.53f);
}

void dessinerPageWeb(C2D_TextBuf textBuffer, const char* url, const char* titre, const char* message, u32 couleurAccent) {
    dessinerRectArrondi(20.0f, 18.0f, 360.0f, 26.0f, 13.0f, 0.5f, C2D_Color32(0xEC, 0xEC, 0xEC, 0xFF));
    C2D_Text txtUrl; C2D_TextParse(&txtUrl, textBuffer, url); C2D_TextOptimize(&txtUrl);
    C2D_DrawText(&txtUrl, C2D_AtBaseline, 32.0f, 35.0f, 0.55f, 0.42f, 0.42f, C2D_Color32(0x40, 0x40, 0x40, 0xFF));
    dessinerCercleParametrique(62.0f, 105.0f, 32.0f, couleurAccent, 0.5f);
    C2D_Text txtTitre; C2D_TextParse(&txtTitre, textBuffer, titre); C2D_TextOptimize(&txtTitre);
    C2D_DrawText(&txtTitre, C2D_AtBaseline, 112.0f, 100.0f, 0.55f, 0.65f, 0.65f, C2D_Color32(0x1B, 0x1C, 0x1E, 0xFF));
    C2D_Text txtMsg; C2D_TextParse(&txtMsg, textBuffer, message); C2D_TextOptimize(&txtMsg);
    C2D_DrawText(&txtMsg, C2D_AtBaseline, 112.0f, 122.0f, 0.55f, 0.45f, 0.45f, C2D_Color32(0x60, 0x60, 0x60, 0xFF));
}

void sauvegarderConfig(const ConfigApp* cfg) {
    FILE* f = fopen(CONFIG_PATH, "w");
    if (!f) return;
    const char* langueCode = !cfg->is_french ? "en" : (cfg->langue_variante == 1 ? "fr-CA" : "fr-FR");
    fprintf(f,
        "{\n"
        "  \"username\": \"%s\",\n"
        "  \"dark_mode\": %s,\n"
        "  \"language\": \"%s\",\n"
        "  \"icon_color\": %d,\n"
        "  \"privacy_accepted\": %s,\n"
        "  \"theme_index\": %d,\n"
        "  \"app_version\": \"%s\"\n"
        "}\n",
        cfg->username,
        cfg->dark_mode ? "true" : "false",
        langueCode,
        cfg->icon_color_index,
        cfg->privacy_accepted ? "true" : "false",
        cfg->theme_index,
        APP_VERSION);
    fclose(f);
}

bool chargerConfig(ConfigApp* cfg) {
    memset(cfg, 0, sizeof(ConfigApp));
    strcpy(cfg->username, "Joueur");
    cfg->dark_mode = false; cfg->is_french = true; cfg->langue_variante = 0; cfg->icon_color_index = 0; cfg->privacy_accepted = false; cfg->theme_index = 0;
    cfg->config_version[0] = '\0';

    FILE* f = fopen(CONFIG_PATH, "r");
    if (!f) return false;
    char buffer[1024]; size_t lu = fread(buffer, 1, sizeof(buffer) - 1, f);
    fclose(f);
    if (lu == 0) return false;
    buffer[lu] = '\0';

    char* p;
    if ((p = strstr(buffer, "\"username\""))) {
        char* q1 = strchr(p, ':'); if (q1) q1 = strchr(q1, '"');
        if (q1) { char* q2 = strchr(q1 + 1, '"'); if (q2) { int len = (int)(q2 - (q1 + 1)); if (len > 0 && len < 32) { strncpy(cfg->username, q1 + 1, len); cfg->username[len] = '\0'; } } }
    }
    if ((p = strstr(buffer, "\"dark_mode\""))) { char seg[24]; strncpy(seg, p, 23); seg[23] = '\0'; cfg->dark_mode = strstr(seg, "true") != NULL; }
    if ((p = strstr(buffer, "\"language\""))) {
        cfg->is_french = (strstr(p, "\"en\"") == NULL);
        cfg->langue_variante = (strstr(p, "\"fr-CA\"") != NULL) ? 1 : 0;
    }
    if ((p = strstr(buffer, "\"icon_color\""))) { char* c = strchr(p, ':'); if (c) sscanf(c, ": %d", &cfg->icon_color_index); }
    if ((p = strstr(buffer, "\"privacy_accepted\""))) { char seg[32]; strncpy(seg, p, 31); seg[31] = '\0'; cfg->privacy_accepted = strstr(seg, "true") != NULL; }
    if ((p = strstr(buffer, "\"theme_index\""))) { char* c = strchr(p, ':'); if (c) sscanf(c, ": %d", &cfg->theme_index); }
    if (cfg->theme_index < 0 || cfg->theme_index >= NB_THEMES) cfg->theme_index = cfg->dark_mode ? 1 : 0;

    if ((p = strstr(buffer, "\"app_version\""))) {
        char* q1 = strchr(p, ':'); if (q1) q1 = strchr(q1, '"');
        if (q1) { char* q2 = strchr(q1 + 1, '"'); if (q2) { int len = (int)(q2 - (q1 + 1)); if (len > 0 && len < (int)sizeof(cfg->config_version)) { strncpy(cfg->config_version, q1 + 1, len); cfg->config_version[len] = '\0'; } } }
    }

    bool versionCorrespond = (cfg->config_version[0] != '\0' && strcmp(cfg->config_version, APP_VERSION) == 0);
    if (!versionCorrespond) return false;

    if (!cfg->privacy_accepted) return false;
    return true;
}

Result httpTelechargerPage(const char* urlDepart, char* outBuffer, size_t outBufferSize, u32* outStatusCode, char* urlFinale, size_t urlFinaleSize) {
    char urlCourante[512];
    strncpy(urlCourante, urlDepart, sizeof(urlCourante) - 1); urlCourante[sizeof(urlCourante) - 1] = '\0';
    Result ret = 0;

    for (int redirections = 0; redirections < 5; redirections++) {
        httpcContext contexte;
        ret = httpcOpenContext(&contexte, HTTPC_METHOD_GET, urlCourante, 0);
        if (R_FAILED(ret)) { if (urlFinale) strncpy(urlFinale, urlCourante, urlFinaleSize - 1); return ret; }

        httpcSetSSLOpt(&contexte, SSLCOPT_DisableVerify);
        httpcAddRequestHeaderField(&contexte, "User-Agent", "Mozilla/5.0 (Nintendo 3DS; homebrew)");
        httpcSetKeepAlive(&contexte, HTTPC_KEEPALIVE_ENABLED);

        ret = httpcBeginRequest(&contexte);
        if (R_FAILED(ret)) { httpcCloseContext(&contexte); if (urlFinale) strncpy(urlFinale, urlCourante, urlFinaleSize - 1); return ret; }

        u32 code = 0; httpcGetResponseStatusCode(&contexte, &code);
        if (outStatusCode) *outStatusCode = code;

        if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
            char location[512]; location[0] = '\0';
            Result rloc = httpcGetResponseHeader(&contexte, "Location", location, sizeof(location));
            httpcCloseContext(&contexte);
            if (R_SUCCEEDED(rloc) && strlen(location) > 0) {
                strncpy(urlCourante, location, sizeof(urlCourante) - 1); urlCourante[sizeof(urlCourante) - 1] = '\0';
                continue;
            }
            outBuffer[0] = '\0';
            if (urlFinale) strncpy(urlFinale, urlCourante, urlFinaleSize - 1);
            return ret;
        }

        u32 telecharge = 0; u32 lu = 0; Result dlret;
        do {
            dlret = httpcDownloadData(&contexte, (u8*)outBuffer + telecharge, (u32)outBufferSize - telecharge - 1, &lu);
            telecharge += lu;
        } while (dlret == (Result)HTTPC_RESULTCODE_DOWNLOADPENDING && telecharge < outBufferSize - 1);

        outBuffer[telecharge] = '\0';
        httpcCloseContext(&contexte);
        if (urlFinale) strncpy(urlFinale, urlCourante, urlFinaleSize - 1);
        return ret;
    }

    outBuffer[0] = '\0';
    if (urlFinale) strncpy(urlFinale, urlCourante, urlFinaleSize - 1);
    return ret;
}

void formaterPourAffichage(const char* source, int offset, char* dest, size_t destSize) {
    int col = 0; size_t di = 0; int srcLen = (int)strlen(source);
    for (int i = offset; i < srcLen && di < destSize - 2; i++) {
        char c = source[i];
        if (c == '\r') continue;
        if (c == '\n') { dest[di++] = '\n'; col = 0; continue; }
        dest[di++] = c; col++;
        if (col >= 58) { dest[di++] = '\n'; col = 0; }
    }
    dest[di] = '\0';
}

static char fbiEntreeNoms[FBI_MAX_ENTREES][FBI_MAX_NOM];
static bool fbiEntreeDossier[FBI_MAX_ENTREES];

void fbiChargerDossier(const char* chemin, int* nbEntreesOut) {
    *nbEntreesOut = 0;
    DIR* d = opendir(chemin);
    if (!d) return;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL && *nbEntreesOut < FBI_MAX_ENTREES) {
        if (strcmp(ent->d_name, ".") == 0) continue;
        copierChaineSure(fbiEntreeNoms[*nbEntreesOut], FBI_MAX_NOM, ent->d_name);
        fbiEntreeDossier[*nbEntreesOut] = (ent->d_type == DT_DIR);
        (*nbEntreesOut)++;
    }
    closedir(d);
}

Result chargerSMDH(u64 titleId, FS_MediaType mediaType, SMDH* smdhOut) {
    Handle handle;
    u32 cheminArchive[4] = {
        (u32)(titleId & 0xFFFFFFFF),
        (u32)(titleId >> 32),
        mediaType,
        0x00000000
    };
    static const u32 cheminFichier[5] = {
        0x00000000, 0x00000000, 0x00000002, 0x6E6F6369, 0x00000000
    };

    FS_Path binArchPath = { PATH_BINARY, sizeof(cheminArchive), cheminArchive };
    FS_Path binFichierPath = { PATH_BINARY, sizeof(cheminFichier), cheminFichier };

    Result r = FSUSER_OpenFileDirectly(&handle, ARCHIVE_SAVEDATA_AND_CONTENT, binArchPath, binFichierPath, FS_OPEN_READ, 0);
    if (R_FAILED(r)) return r;

    u32 luOctets = 0;
    r = FSFILE_Read(handle, &luOctets, 0, smdhOut, sizeof(SMDH));
    FSFILE_Close(handle);
    return r;
}

bool chargerTextureIcone(const SMDH* smdh, C3D_Tex* texOut, Tex3DS_SubTexture* subtexOut, C2D_Image* imgOut, bool* chargeeOut) {
    if (*chargeeOut) { C3D_TexDelete(texOut); *chargeeOut = false; }

    if (!C3D_TexInit(texOut, 64, 64, GPU_RGB565)) {
        return false;
    }
    memset(texOut->data, 0, 64 * 64 * sizeof(u16));

    u16* dest = (u16*)texOut->data;
    const u16* src = (const u16*)smdh->icone_grande;
    for (int rangeeTuile = 0; rangeeTuile < 48; rangeeTuile += 8) {
        memcpy(dest, src, 48 * 8 * sizeof(u16));
        src += 48 * 8;
        dest += 64 * 8;
    }
    C3D_TexSetFilter(texOut, GPU_LINEAR, GPU_LINEAR);

    subtexOut->width = 48; subtexOut->height = 48;
    subtexOut->left = 0.0f; subtexOut->top = 1.0f;
    subtexOut->right = 48.0f / 64.0f; subtexOut->bottom = 1.0f - (48.0f / 64.0f);
    imgOut->tex = texOut; imgOut->subtex = subtexOut;
    *chargeeOut = true;
    return true;
}

void verifierCartoucheInseree(bool langueFrancaise) {
    bool inserted = false;
    FSUSER_CardSlotIsInserted(&inserted);

    if (!inserted) {
        cartInsereActuel = false;
        cartInserePrecedent = false;
        cartTitleIdActuel = 0;
        cartIconeChargee = false;
        return;
    }

    cartInsereActuel = true;
    if (cartInserePrecedent) return;

    u32 nbTitres = 0;
    if (R_FAILED(AM_GetTitleCount(MEDIATYPE_GAME_CARD, &nbTitres)) || nbTitres == 0) {
        copierChaineSure(cartNomAffiche, sizeof(cartNomAffiche), langueFrancaise ? "Cartouche illisible" : "Unreadable cartridge");
        cartIconeChargee = false; cartInserePrecedent = true; return;
    }

    u64 titleId = 0;
    if (R_FAILED(AM_GetTitleList(&nbTitres, MEDIATYPE_GAME_CARD, 1, &titleId))) {
        copierChaineSure(cartNomAffiche, sizeof(cartNomAffiche), langueFrancaise ? "Cartouche illisible" : "Unreadable cartridge");
        cartIconeChargee = false; cartInserePrecedent = true; return;
    }
    cartTitleIdActuel = titleId;

    SMDH smdh; memset(&smdh, 0, sizeof(smdh));
    if (R_SUCCEEDED(chargerSMDH(titleId, MEDIATYPE_GAME_CARD, &smdh)) && smdh.magic == 0x48444D53) {
        char nomUTF8[64]; memset(nomUTF8, 0, sizeof(nomUTF8));
        int langueIdx = langueFrancaise ? 3 : 1;
        utf16_to_utf8((u8*)nomUTF8, smdh.titres[langueIdx].description_courte, sizeof(nomUTF8) - 1);
        if (nomUTF8[0] == '\0') copierChaineSure(nomUTF8, sizeof(nomUTF8), langueFrancaise ? "Jeu insere" : "Inserted game");
        copierChaineSure(cartNomAffiche, sizeof(cartNomAffiche), nomUTF8);
        if (!chargerTextureIcone(&smdh, &cartIconeTex, &cartIconeSubtex, &cartIconeImage, &cartIconeChargee)) cartIconeChargee = false;
    } else {
        copierChaineSure(cartNomAffiche, sizeof(cartNomAffiche), langueFrancaise ? "Jeu insere" : "Inserted game");
        cartIconeChargee = false;
    }
    cartInserePrecedent = true;
}

void appliquerTheme(int themeIndex, ThemeCouleurs* out) {
    switch (themeIndex) {
        default:
        case 0:
            out->bg_top    = C2D_Color32(0xF0, 0xF0, 0xF0, 0xFF);
            out->bg_bottom = C2D_Color32(0xE0, 0xE0, 0xE0, 0xFF);
            out->text_main = C2D_Color32(0x1B, 0x1C, 0x1E, 0xFF);
            out->card_bg   = C2D_Color32(0xD0, 0xD0, 0xD0, 0xFF);
            out->rond_gris = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
            break;
        case 1:
            out->bg_top    = C2D_Color32(0x1B, 0x1C, 0x1E, 0xFF);
            out->bg_bottom = C2D_Color32(0x25, 0x26, 0x2A, 0xFF);
            out->text_main = C2D_Color32(0xEA, 0xEA, 0xEA, 0xFF);
            out->card_bg   = C2D_Color32(0x3A, 0x3B, 0x3E, 0xFF);
            out->rond_gris = C2D_Color32(0x60, 0x63, 0x68, 0xFF);
            break;
    }
}

// ================= YOUTUBE (URL uniquement) =================
// Ecran "Youtube" simplifie : ne fonctionne que par saisie manuelle d'une
// URL de video (pas de navigation/recherche). L'appli verifie juste que
// l'adresse est joignable (requete HTTP) puis affiche un lecteur factice
// avec l'URL et un historique des dernieres adresses saisies.

void ytAjouterHistorique(const char* url) {
    if (strlen(url) == 0) return;
    if (ytHistoriqueNb > 0 && strcmp(ytHistorique[ytHistoriqueNb - 1], url) == 0) return;
    if (ytHistoriqueNb >= YT_HISTORIQUE_MAX) {
        memmove(ytHistorique[0], ytHistorique[1], (YT_HISTORIQUE_MAX - 1) * YT_URL_MAX);
        ytHistoriqueNb = YT_HISTORIQUE_MAX - 1;
    }
    copierChaineSure(ytHistorique[ytHistoriqueNb], YT_URL_MAX, url);
    ytHistoriqueNb++;
}

const char* ytLibelleUrl(const char* url) {
    if (strcmp(url, YT_DEFAULT_URL) == 0) return YT_DEFAULT_LABEL;
    return url;
}

void ytReinitialiser(void) {
    copierChaineSure(ytUrlActuelle, sizeof(ytUrlActuelle), YT_DEFAULT_URL);
    ytUrlValide = false;
    ytLectureEnCours = false;
    ytTitrePage[0] = '\0';
    ytDernierStatutHttp = 0;
}

void ytChargerUrl(const char* url, bool langueFrancaise) {
    copierChaineSure(ytUrlActuelle, sizeof(ytUrlActuelle), url);
    static char tamponPage[2048];
    char urlFinale[YT_URL_MAX];
    Result r = httpTelechargerPage(url, tamponPage, sizeof(tamponPage), &ytDernierStatutHttp, urlFinale, sizeof(urlFinale));
    ytUrlValide = R_SUCCEEDED(r) && ytDernierStatutHttp >= 200 && ytDernierStatutHttp < 400;
    ytLectureEnCours = ytUrlValide;
    if (ytUrlValide) {
        ytAjouterHistorique(url);
        copierChaineSure(ytTitrePage, sizeof(ytTitrePage), langueFrancaise ? "Video prete a etre lue" : "Video ready to play");
    } else {
        copierChaineSure(ytTitrePage, sizeof(ytTitrePage), langueFrancaise ? "Adresse injoignable" : "Address unreachable");
    }
}
// ============ FIN YOUTUBE ============

// ================= DOSSIERS DE L'APPLICATION =================
// Verifie/cree l'arborescence sdmc:/3ds/horizon-ctr/ et son sous-dossier
// crash/, utilisee pour le fichier de configuration et les rapports de
// plantage. mkdir() echoue silencieusement (EEXIST) si le dossier existe deja.
void assurerDossiersApplication(void) {
    mkdir("sdmc:/3ds", 0777);
    mkdir(APP_DOSSIER, 0777);
    mkdir(CRASH_DOSSIER, 0777);
}

// ================= GESTION DES CRASHS =================
// Attrape les signaux fatals (segfault, abort, erreur arithmetique...) et
// ecrit un rapport horodate dans sdmc:/3ds/horizon-ctr/crash/ avant de
// quitter proprement l'application.
static void gestionnaireCrash(int signal) {
    const char* nomSignal;
    switch (signal) {
        case SIGSEGV: nomSignal = "SIGSEGV (acces memoire invalide)"; break;
        case SIGABRT: nomSignal = "SIGABRT (abort)"; break;
        case SIGFPE:  nomSignal = "SIGFPE (erreur arithmetique)"; break;
        case SIGILL:  nomSignal = "SIGILL (instruction illegale)"; break;
        case SIGBUS:  nomSignal = "SIGBUS (erreur de bus)"; break;
        default:      nomSignal = "signal inconnu"; break;
    }

    mkdir("sdmc:/3ds", 0777);
    mkdir(APP_DOSSIER, 0777);
    mkdir(CRASH_DOSSIER, 0777);

    time_t tSec = time(NULL);
    struct tm* h = localtime(&tSec);
    char cheminLog[160];
    snprintf(cheminLog, sizeof(cheminLog), "%s/crash.log", CRASH_DOSSIER);

    FILE* f = fopen(cheminLog, "a");
    if (f) {
        fprintf(f,
            "===== Crash Report =====\n"
            "Application : %s %s\n"
            "Date        : %04d-%02d-%02d %02d:%02d:%02d\n"
            "Signal      : %s (code %d)\n"
            "=========================\n\n",
            APP_NAME, APP_VERSION,
            h->tm_year + 1900, h->tm_mon + 1, h->tm_mday, h->tm_hour, h->tm_min, h->tm_sec,
            nomSignal, signal);
        fclose(f);
    }

    char cheminTxt[160];
    snprintf(cheminTxt, sizeof(cheminTxt), "%s/crash.txt", CRASH_DOSSIER);
    FILE* ft = fopen(cheminTxt, "w");
    if (ft) {
        fprintf(ft,
            "Horizon CTR a rencontre un probleme et a du s'arreter.\n\n"
            "Date   : %04d-%02d-%02d %02d:%02d:%02d\n"
            "Cause  : %s\n"
            "Version: %s\n\n"
            "Un historique complet des plantages est conserve dans crash.log,\n"
            "dans ce meme dossier.\n",
            h->tm_year + 1900, h->tm_mon + 1, h->tm_mday, h->tm_hour, h->tm_min, h->tm_sec,
            nomSignal, APP_VERSION);
        fclose(ft);
    }

    exit(1);
}

void installerGestionnaireCrash(void) {
    signal(SIGSEGV, gestionnaireCrash);
    signal(SIGABRT, gestionnaireCrash);
    signal(SIGFPE, gestionnaireCrash);
    signal(SIGILL, gestionnaireCrash);
    signal(SIGBUS, gestionnaireCrash);
}

int main(void) {
    installerGestionnaireCrash();
    assurerDossiersApplication();

    gfxInitDefault(); osSetSpeedupEnable(true); ptmuInit(); acInit(); cfguInit(); romfsInit();
    httpcInit(0x4000);
    amInit();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(C2D_DEFAULT_MAX_OBJECTS); C2D_Prepare();
    C3D_RenderTarget* top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT); C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

    // ================= ECRAN DE DEMARRAGE (BOOT) =================
    // Affiche romfs:/13.t3x (999x599) en plein ecran sur l'ecran du haut
    // pendant 5 secondes, avec une barre de chargement noire sur fond blanc
    // sur l'ecran du bas.
    {
        C2D_SpriteSheet bootSheet = C2D_SpriteSheetLoad("romfs:/13.t3x");
        bool bootImgLoaded = (bootSheet != NULL);
        const int BOOT_DUREE_FRAMES = 300; // 5 secondes a 60 IPS
        int bootCompteur = 0;

        while (aptMainLoop() && bootCompteur < BOOT_DUREE_FRAMES) {
            hidScanInput();

            C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

            C2D_SceneBegin(top);
            C2D_TargetClear(top, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
            if (bootImgLoaded) {
                C2D_Image imgBoot = C2D_SpriteSheetGetImage(bootSheet, 0);
                float scaleX = 400.0f / imgBoot.subtex->width;
                float scaleY = 240.0f / imgBoot.subtex->height;
                C2D_DrawImageAt(imgBoot, 0.0f, 0.0f, 0.5f, NULL, scaleX, scaleY);
            }

            C2D_SceneBegin(bottom);
            C2D_TargetClear(bottom, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
            C2D_ViewReset();
            float barreX = 40.0f, barreY = 110.0f, barreW = 240.0f, barreH = 20.0f;
            float ratioBoot = (float)bootCompteur / (float)BOOT_DUREE_FRAMES;
            dessinerRectArrondi(barreX, barreY, barreW, barreH, 6.0f, 0.5f, C2D_Color32(0xE2, 0xE2, 0xE2, 0xFF));
            if (ratioBoot > 0.02f) dessinerRectArrondi(barreX, barreY, barreW * ratioBoot, barreH, 6.0f, 0.51f, C2D_Color32(0x00, 0x00, 0x00, 0xFF));

            C3D_FrameEnd(0);
            bootCompteur++;
        }

        if (bootImgLoaded) C2D_SpriteSheetFree(bootSheet);
    }

    themeSombre.bg_top = C2D_Color32(0x1B, 0x1C, 0x1E, 0xFF); themeSombre.bg_bottom = C2D_Color32(0x25, 0x26, 0x2A, 0xFF);
    themeSombre.text_main = C2D_Color32(0xEA, 0xEA, 0xEA, 0xFF); themeSombre.card_bg = C2D_Color32(0x3A, 0x3B, 0x3E, 0xFF);
    themeSombre.rond_gris = C2D_Color32(0x60, 0x63, 0x68, 0xFF);

    ModeSelection mode = FOCUS_HAUT; int jeuSelectionne = 0; int optionBasSelectionnee = -1; float scrollX = 0.0f; float curseurX = 20.0f;
    int etatCourant = 0; bool isDarkMode = false; bool isFrench = true; int paramSelect = 0; int profilOptionSelect = 0; int fbiCursor = 0; int rosalinaCursor = 0;
    int themeIndex = 1;

    char pseudoUtilisateur[32] = "Adam"; u16 profilUsernameW[16]; memset(profilUsernameW, 0, sizeof(profilUsernameW));
    if (R_SUCCEEDED(CFGU_GetConfigInfoBlk2(0x1C, 0x000A0000, (u8*)profilUsernameW))) {
        for(int i = 0; i < 16; i++) { pseudoUtilisateur[i] = (char)profilUsernameW[i]; if(profilUsernameW[i] == 0) break; }
    }

    int iconeCouleurIndex = 0; u32 couleursIcone[3] = { C2D_Color32(0, 120, 240, 255), C2D_Color32(0, 200, 80, 255), C2D_Color32(230, 50, 50, 255) };
    int navPage = 0;
    static bool appVisible[NB_JEUX_TOTAL_MAX];
    for (int i = 0; i < NB_JEUX_TOTAL_MAX; i++) appVisible[i] = true;
    int appManagerCursor = 0; int appMgrScroll = 0;

    int powerCursor = 0;

    int photoCursor = 0; bool photoPleinEcran = false;
    u32 couleursCielDemo[NB_PHOTOS_DEMO] = {
        C2D_Color32(0x8E, 0xCB, 0xFF, 0xFF), C2D_Color32(0xFF, 0xB6, 0x8E, 0xFF), C2D_Color32(0xB6, 0xFF, 0xB0, 0xFF),
        C2D_Color32(0xFF, 0xE0, 0x8E, 0xFF), C2D_Color32(0xC9, 0xB6, 0xFF, 0xFF), C2D_Color32(0x8E, 0xFF, 0xE4, 0xFF),
        C2D_Color32(0xFF, 0x8E, 0xB6, 0xFF), C2D_Color32(0xB0, 0xB0, 0xB0, 0xFF), C2D_Color32(0x8E, 0xA8, 0xFF, 0xFF)
    };
    u32 couleurMontagneDemo = C2D_Color32(0x3A, 0x5A, 0x40, 0xFF);

    int fbiMode = 0;
    char fbiCheminActuel[512] = "sdmc:/";
    int fbiNbEntrees = 0; int fbiCursorListe = 0; int fbiScrollListe = 0; bool fbiAccesRefuse = false;

    ConfigApp configApp; int setupEtape = 0; int setupProfilFocus = 0; int setupPreparationCompteur = 0;
    int langueIndex = 1; // 0 = Anglais, 1 = Francais (France), 2 = Francais (Canada)
    bool configPresente = chargerConfig(&configApp);
    if (configPresente) {
        copierChaineSure(pseudoUtilisateur, sizeof(pseudoUtilisateur), configApp.username);
        isDarkMode = configApp.dark_mode; isFrench = configApp.is_french; iconeCouleurIndex = configApp.icon_color_index;
        themeIndex = configApp.theme_index;
        langueIndex = !isFrench ? 0 : (configApp.langue_variante == 1 ? 2 : 1);
        etatCourant = 0;
    } else {
        copierChaineSure(pseudoUtilisateur, sizeof(pseudoUtilisateur), configApp.username);
        isDarkMode = configApp.dark_mode; isFrench = configApp.is_french; iconeCouleurIndex = configApp.icon_color_index;
        themeIndex = configApp.theme_index;
        langueIndex = !isFrench ? 0 : (configApp.langue_variante == 1 ? 2 : 1);
        copierChaineSure(configApp.username, sizeof(configApp.username), pseudoUtilisateur);
        configApp.privacy_accepted = false;
        etatCourant = 20; setupEtape = 0;
    }

    {
        static u64 sdTitresBruts[MAX_APPS_AUTO];
        u32 sdNbBruts = 0;
        AM_GetTitleCount(MEDIATYPE_SD, &sdNbBruts);
        if (sdNbBruts > MAX_APPS_AUTO) sdNbBruts = MAX_APPS_AUTO;
        AM_GetTitleList(&sdNbBruts, MEDIATYPE_SD, sdNbBruts, sdTitresBruts);

        nbAppsAuto = 0;
        int langueIdx = isFrench ? 3 : 1;
        for (u32 i = 0; i < sdNbBruts && nbAppsAuto < MAX_APPS_AUTO; i++) {
            if ((u32)(sdTitresBruts[i] >> 32) != 0x00040000) continue;
            AppInfo* app = &appsAuto[nbAppsAuto];
            app->titleId = sdTitresBruts[i];
            app->iconeChargee = false;
            SMDH smdh; memset(&smdh, 0, sizeof(smdh));
            if (R_SUCCEEDED(chargerSMDH(app->titleId, MEDIATYPE_SD, &smdh)) && smdh.magic == 0x48444D53) {
                utf16_to_utf8((u8*)app->nom, smdh.titres[langueIdx].description_courte, sizeof(app->nom) - 1);
                if (app->nom[0] == '\0') copierChaineSure(app->nom, sizeof(app->nom), isFrench ? "Sans nom" : "Unnamed");
                chargerTextureIcone(&smdh, &app->iconeTex, &app->iconeSubtex, &app->iconeImage, &app->iconeChargee);
            } else {
                copierChaineSure(app->nom, sizeof(app->nom), isFrench ? "Application inconnue" : "Unknown application");
            }
            nbAppsAuto++;
        }
    }
    int nbJeuxTotal = NB_JEUX_FIXES + nbAppsAuto;

    static char urlActuelle[128] = "https://example.com";
    static char pageBuffer[4096];
    int browserScroll = 0; bool browserErreur = false; u32 dernierStatutHttp = 0;

    C2D_SpriteSheet spriteSheets[NB_RONDS_BAS]; bool imgLoaded[NB_RONDS_BAS] = {false};
    for (int i = 0; i < NB_RONDS_BAS; i++) {
        char path[64]; snprintf(path, sizeof(path), "romfs:/%d.t3x", i + 1); spriteSheets[i] = C2D_SpriteSheetLoad(path);
        if (spriteSheets[i]) imgLoaded[i] = true;
    }

    C2D_SpriteSheet browserSheet; bool browserImgLoaded = false; browserSheet = C2D_SpriteSheetLoad("romfs:/9.t3x"); if (browserSheet) browserImgLoaded = true;
    C2D_SpriteSheet fbiSheet; bool fbiImgLoaded = false; fbiSheet = C2D_SpriteSheetLoad("romfs:/7.t3x"); if (fbiSheet) fbiImgLoaded = true;
    C2D_SpriteSheet hbSheet; bool hbImgLoaded = false; hbSheet = C2D_SpriteSheetLoad("romfs:/10.t3x"); if (hbSheet) hbImgLoaded = true;
    C2D_SpriteSheet ytSheet; bool ytImgLoaded = false; ytSheet = C2D_SpriteSheetLoad("romfs:/11.t3x"); if (ytSheet) ytImgLoaded = true;
    C2D_SpriteSheet checkSheet; bool checkImgLoaded = false; checkSheet = C2D_SpriteSheetLoad("romfs:/12.t3x"); if (checkSheet) checkImgLoaded = true;

    u32 totalTextMemory = 4096;
    C2D_TextBuf textBuffer = C2D_TextBufNew(totalTextMemory);

    static float tailleAnimHaut[NB_JEUX_TOTAL_MAX];
    for (int i = 0; i < NB_JEUX_TOTAL_MAX; i++) tailleAnimHaut[i] = 110.0f;
    float tailleAnimBas[NB_RONDS_BAS];
    for (int i = 0; i < NB_RONDS_BAS; i++) tailleAnimBas[i] = 40.0f;

    while (aptMainLoop()) {
        hidScanInput(); u32 kDown = hidKeysDown(); u32 kHeld = hidKeysHeld(); touchPosition touch; hidTouchRead(&touch);

        cartVerifCompteur++;
        if (cartVerifCompteur >= 30) { cartVerifCompteur = 0; verifierCartoucheInseree(isFrench); }

        u32 comboSecret = KEY_SELECT | KEY_UP | KEY_X | KEY_B | KEY_L;
        bool enConfigInitiale = (etatCourant >= 20 && etatCourant <= 24);
        if ((kHeld & comboSecret) == comboSecret && !enConfigInitiale && etatCourant != 14) etatCourant = 100;
        float sizeBottom = 40.0f; float spacingBottom = 12.0f; float startXBottom = 10.0f;
        float photoGridX = 30.0f, photoGridY = 20.0f, photoCellSize = 62.0f, photoCellGap = 12.0f;

        if (etatCourant == 20) {
            // Etape 1 : selection de la langue (Anglais / Francais France / Francais Canada)
            if (kDown & (KEY_UP | KEY_CPAD_UP | KEY_DUP)) { if (langueIndex > 0) langueIndex--; }
            if (kDown & (KEY_DOWN | KEY_CPAD_DOWN | KEY_DDOWN)) { if (langueIndex < 2) langueIndex++; }
            if (kDown & KEY_TOUCH) {
                float lw = 220.0f, lh = 32.0f, gap = 8.0f;
                float ly0 = 88.0f, ly1 = ly0 + lh + gap, ly2 = ly1 + lh + gap;
                float lx = 200.0f - lw / 2.0f;
                if (touch.px >= lx && touch.px <= lx + lw) {
                    if (touch.py >= ly0 && touch.py <= ly0 + lh) langueIndex = 0;
                    else if (touch.py >= ly1 && touch.py <= ly1 + lh) langueIndex = 1;
                    else if (touch.py >= ly2 && touch.py <= ly2 + lh) langueIndex = 2;
                }
            }
            isFrench = (langueIndex != 0);
            configApp.langue_variante = (langueIndex == 2) ? 1 : 0;
            if (kDown & KEY_A) { setupEtape = 1; etatCourant = 21; setupProfilFocus = 0; }
        } else if (etatCourant == 21) {
            // Etape 2 : creation du profil (pseudo + couleur d'avatar)
            if (kDown & (KEY_UP | KEY_DOWN | KEY_CPAD_UP | KEY_CPAD_DOWN)) setupProfilFocus = !setupProfilFocus;
            if (setupProfilFocus == 1) {
                if (kDown & (KEY_RIGHT | KEY_CPAD_RIGHT)) iconeCouleurIndex = (iconeCouleurIndex + 1) % 3;
                if (kDown & (KEY_LEFT | KEY_CPAD_LEFT)) iconeCouleurIndex = (iconeCouleurIndex - 1 + 3) % 3;
            }
            if ((kDown & KEY_A) && setupProfilFocus == 0) {
                static SwkbdState swkbd; char tentativeNom[32]; swkbdInit(&swkbd, SWKBD_TYPE_NORMAL, 2, -1);
                swkbdSetHintText(&swkbd, isFrench ? "Entrez votre pseudo..." : "Enter your username...");
                swkbdSetInitialText(&swkbd, pseudoUtilisateur);
                swkbdInputText(&swkbd, tentativeNom, sizeof(tentativeNom));
                if (strlen(tentativeNom) > 0) copierChaineSure(pseudoUtilisateur, sizeof(pseudoUtilisateur), tentativeNom);
                copierChaineSure(configApp.username, sizeof(configApp.username), pseudoUtilisateur);
            }
            if (kDown & KEY_Y) {
                configApp.icon_color_index = iconeCouleurIndex;
                setupEtape = 2; etatCourant = 22;
            }
        } else if (etatCourant == 22) {
            // Etape 3 : conditions de confidentialite
            if (kDown & KEY_A) {
                configApp.privacy_accepted = true;
                configApp.dark_mode = isDarkMode; configApp.is_french = isFrench; configApp.icon_color_index = iconeCouleurIndex;
                configApp.theme_index = themeIndex;
                sauvegarderConfig(&configApp);
                setupEtape = 3; etatCourant = 23; setupPreparationCompteur = 0;
            }
        } else if (etatCourant == 23) {
            // Etape 4 : preparation du menu (progression automatique)
            setupPreparationCompteur++;
            if (setupPreparationCompteur >= 150) { setupEtape = 4; etatCourant = 24; }
        } else if (etatCourant == 24) {
            // Etape 5 : fini
            if (kDown & KEY_A) {
                mode = FOCUS_HAUT; jeuSelectionne = 0; optionBasSelectionnee = -1; scrollX = 0.0f; curseurX = 20.0f;
                etatCourant = 0;
            }
        } else if (etatCourant == 0) {
            if (kDown & KEY_A) {
                if (mode == FOCUS_HAUT) {
                    if (appVisible[jeuSelectionne]) {
                        if (jeuSelectionne == 0) {
                            if (cartInsereActuel && cartTitleIdActuel != 0) {
                                u8 param[0x300]; memset(param, 0, sizeof(param));
                                u8 hmac[0x20]; memset(hmac, 0, sizeof(hmac));
                                APT_PrepareToDoApplicationJump(0, cartTitleIdActuel, MEDIATYPE_GAME_CARD);
                                APT_DoApplicationJump(param, sizeof(param), hmac);
                            }
                        }
                        else if (jeuSelectionne == 1) { etatCourant = 9; navPage = 0; }
                        else if (jeuSelectionne == 2) { etatCourant = 11; fbiCursor = 0; fbiMode = 0; fbiAccesRefuse = false; }
                        else if (jeuSelectionne == 3) { break; }
                        else if (jeuSelectionne == 4) { etatCourant = 17; ytReinitialiser(); }
                        else if (jeuSelectionne >= NB_JEUX_FIXES) {
                            int k = jeuSelectionne - NB_JEUX_FIXES;
                            if (k < nbAppsAuto && appsAuto[k].titleId != 0) {
                                u8 param[0x300]; memset(param, 0, sizeof(param));
                                u8 hmac[0x20]; memset(hmac, 0, sizeof(hmac));
                                APT_PrepareToDoApplicationJump(0, appsAuto[k].titleId, MEDIATYPE_SD);
                                APT_DoApplicationJump(param, sizeof(param), hmac);
                            }
                        }
                    }
                } else if (mode == FOCUS_PROFIL) { etatCourant = 7; profilOptionSelect = 0; }
                else if (mode == FOCUS_BAS && optionBasSelectionnee != -1) {
                    if (optionBasSelectionnee == 0) etatCourant = 5;      
                    else if (optionBasSelectionnee == 1) etatCourant = 2; 
                    else if (optionBasSelectionnee == 2) { etatCourant = 12; photoPleinEcran = false; } 
                    else if (optionBasSelectionnee == 3) etatCourant = 1;  
                    else if (optionBasSelectionnee == 4) etatCourant = 3;  
                    else { etatCourant = 6; powerCursor = 0; }             
                }
            }
            if (mode == FOCUS_HAUT) {
                if (kDown & (KEY_RIGHT | KEY_CPAD_RIGHT)) if (jeuSelectionne < nbJeuxTotal - 1) jeuSelectionne++;
                if (kDown & (KEY_LEFT | KEY_CPAD_LEFT)) if (jeuSelectionne > 0) jeuSelectionne--;
                if (kDown & (KEY_UP | KEY_CPAD_UP)) mode = FOCUS_PROFIL;
                if (kDown & (KEY_DOWN | KEY_DDOWN)) { mode = FOCUS_BAS; optionBasSelectionnee = 0; }
            } else if (mode == FOCUS_PROFIL) {
                if (kDown & (KEY_DOWN | KEY_DDOWN)) mode = FOCUS_HAUT;
            } else {
                if (kDown & (KEY_RIGHT | KEY_CPAD_RIGHT)) optionBasSelectionnee = (optionBasSelectionnee + 1) % NB_RONDS_BAS;
                if (kDown & (KEY_LEFT | KEY_CPAD_LEFT)) optionBasSelectionnee = (optionBasSelectionnee - 1 + NB_RONDS_BAS) % NB_RONDS_BAS;
                if (kDown & (KEY_UP | KEY_CPAD_UP)) { mode = FOCUS_HAUT; optionBasSelectionnee = -1; }
            }
            if (kDown & KEY_TOUCH) {
                if (touch.py >= 100.0f && touch.py <= 100.0f + sizeBottom) {
                    for (int i = 0; i < NB_RONDS_BAS; i++) {
                        float currentX = startXBottom + (i * (sizeBottom + spacingBottom));
                        if (touch.px >= currentX && touch.px <= (currentX + sizeBottom)) { mode = FOCUS_BAS; optionBasSelectionnee = i; break; }
                    }
                } else if (touch.py < 45.0f && touch.px < 50.0f) mode = FOCUS_PROFIL;
                else if (touch.py < 100.0f) { mode = FOCUS_HAUT; optionBasSelectionnee = -1; }
            }
        } else {
            if ((kDown & KEY_SELECT) && !enConfigInitiale) {
                if (etatCourant == 9 && navPage > 0) navPage--;
                else if (etatCourant == 8 || etatCourant == 15) etatCourant = 3;
                else if (etatCourant == 11 && fbiMode == 1) fbiMode = 0;
                else etatCourant = 0;
            }
            if (etatCourant == 17) {
                if (kDown & KEY_A) {
                    static SwkbdState swkbdYt; char urlSaisie[YT_URL_MAX];
                    swkbdInit(&swkbdYt, SWKBD_TYPE_NORMAL, 2, -1);
                    swkbdSetHintText(&swkbdYt, isFrench ? "URL de la video Youtube..." : "Youtube video URL...");
                    swkbdSetInitialText(&swkbdYt, ytUrlActuelle);
                    swkbdInputText(&swkbdYt, urlSaisie, sizeof(urlSaisie));
                    if (strlen(urlSaisie) > 0) ytChargerUrl(urlSaisie, isFrench);
                }
                if (kDown & KEY_X) {
                    if (ytHistoriqueNb > 0) ytChargerUrl(ytHistorique[ytHistoriqueNb - 1], isFrench);
                }
                if (kDown & KEY_Y) {
                    ytChargerUrl(YT_DEFAULT_URL, isFrench);
                }
                if ((kDown & KEY_B) && ytLectureEnCours) ytLectureEnCours = false;
            }
            if (etatCourant == 11) {
                if (fbiMode == 0) {
                    if (kDown & (KEY_UP | KEY_CPAD_UP)) if (fbiCursor > 0) fbiCursor--;
                    if (kDown & (KEY_DOWN | KEY_CPAD_DOWN)) if (fbiCursor < 4) fbiCursor++;
                    if (kDown & KEY_A) {
                        if (fbiCursor == 0) {
                            copierChaineSure(fbiCheminActuel, sizeof(fbiCheminActuel), "sdmc:/");
                            fbiChargerDossier(fbiCheminActuel, &fbiNbEntrees);
                            fbiMode = 1; fbiCursorListe = 0; fbiScrollListe = 0; fbiAccesRefuse = false;
                        } else {
                            fbiAccesRefuse = true; 
                        }
                    }
                } else {
                    if (kDown & (KEY_UP | KEY_CPAD_UP)) { if (fbiCursorListe > 0) fbiCursorListe--; if (fbiCursorListe < fbiScrollListe) fbiScrollListe = fbiCursorListe; }
                    if (kDown & (KEY_DOWN | KEY_CPAD_DOWN)) { if (fbiCursorListe < fbiNbEntrees - 1) fbiCursorListe++; if (fbiCursorListe >= fbiScrollListe + 8) fbiScrollListe = fbiCursorListe - 7; }
                    if (kDown & KEY_A) {
                        if (fbiNbEntrees > 0 && fbiEntreeDossier[fbiCursorListe]) {
                            char nouveauChemin[512];
                            int lenActuel = (int)strlen(fbiCheminActuel);
                            snprintf(nouveauChemin, sizeof(nouveauChemin), "%s%s%s", fbiCheminActuel, (lenActuel > 0 && fbiCheminActuel[lenActuel - 1] == '/') ? "" : "/", fbiEntreeNoms[fbiCursorListe]);
                            copierChaineSure(fbiCheminActuel, sizeof(fbiCheminActuel), nouveauChemin);
                            fbiChargerDossier(fbiCheminActuel, &fbiNbEntrees);
                            fbiCursorListe = 0; fbiScrollListe = 0;
                        }
                    }
                    if (kDown & KEY_B) {
                        if (strcmp(fbiCheminActuel, "sdmc:/") == 0) {
                            fbiMode = 0;
                        } else {
                            int len = (int)strlen(fbiCheminActuel);
                            if (len > 0 && fbiCheminActuel[len - 1] == '/') fbiCheminActuel[len - 1] = '\0';
                            char* dernierSlash = strrchr(fbiCheminActuel, '/');
                            if (dernierSlash) *(dernierSlash + 1) = '\0';
                            fbiChargerDossier(fbiCheminActuel, &fbiNbEntrees);
                            fbiCursorListe = 0; fbiScrollListe = 0;
                        }
                    }
                }
            }
            if (etatCourant == 100) {
                if (kDown & (KEY_UP | KEY_CPAD_UP)) if (rosalinaCursor > 0) rosalinaCursor--;
                if (kDown & (KEY_DOWN | KEY_CPAD_DOWN)) if (rosalinaCursor < 3) rosalinaCursor++;
            }
            if (etatCourant == 7) {
                if (kDown & (KEY_UP | KEY_DOWN | KEY_CPAD_UP | KEY_CPAD_DOWN)) profilOptionSelect = !profilOptionSelect;
                if (kDown & (KEY_A)) {
                    if (profilOptionSelect == 0) {
                        static SwkbdState swkbd; char tentativeNom[32]; swkbdInit(&swkbd, SWKBD_TYPE_NORMAL, 2, -1);
                        swkbdSetHintText(&swkbd, isFrench ? "Entrez votre nom..." : "Enter your name...");
                        swkbdInputText(&swkbd, tentativeNom, sizeof(tentativeNom));
                        if (strlen(tentativeNom) > 0) {
                            copierChaineSure(pseudoUtilisateur, sizeof(pseudoUtilisateur), tentativeNom);
                            copierChaineSure(configApp.username, sizeof(configApp.username), pseudoUtilisateur);
                            sauvegarderConfig(&configApp);
                        }
                    }
                }
                if (kDown & (KEY_LEFT | KEY_RIGHT | KEY_CPAD_LEFT | KEY_CPAD_RIGHT)) {
                    if (profilOptionSelect == 1) {
                        if (kDown & (KEY_RIGHT | KEY_CPAD_RIGHT)) iconeCouleurIndex = (iconeCouleurIndex + 1) % 3;
                        if (kDown & (KEY_LEFT | KEY_CPAD_LEFT)) iconeCouleurIndex = (iconeCouleurIndex - 1 + 3) % 3;
                        configApp.icon_color_index = iconeCouleurIndex; sauvegarderConfig(&configApp);
                    }
                }
            }
            if (etatCourant == 3) {
                if (kDown & (KEY_UP | KEY_CPAD_UP)) if (paramSelect > 0) paramSelect--;
                if (kDown & (KEY_DOWN | KEY_CPAD_DOWN)) if (paramSelect < 11) paramSelect++;
                if (kDown & (KEY_LEFT | KEY_RIGHT | KEY_CPAD_LEFT | KEY_CPAD_RIGHT | KEY_A)) {
                    if (paramSelect == 2) {
                        if (kDown & (KEY_RIGHT | KEY_CPAD_RIGHT)) themeIndex = (themeIndex + 1) % NB_THEMES;
                        else if (kDown & (KEY_LEFT | KEY_CPAD_LEFT)) themeIndex = (themeIndex - 1 + NB_THEMES) % NB_THEMES;
                        else themeIndex = (themeIndex + 1) % NB_THEMES;
                        isDarkMode = (themeIndex == 1);
                        configApp.dark_mode = isDarkMode; configApp.theme_index = themeIndex; sauvegarderConfig(&configApp);
                    }
                    if (paramSelect == 7) {
                        if (kDown & (KEY_RIGHT | KEY_CPAD_RIGHT)) langueIndex = (langueIndex + 1) % 3;
                        else if (kDown & (KEY_LEFT | KEY_CPAD_LEFT)) langueIndex = (langueIndex - 1 + 3) % 3;
                        else langueIndex = (langueIndex + 1) % 3;
                        isFrench = (langueIndex != 0);
                        configApp.is_french = isFrench; configApp.langue_variante = (langueIndex == 2) ? 1 : 0;
                        sauvegarderConfig(&configApp); cartInserePrecedent = false;
                    }
                }
                if ((kDown & KEY_A) && paramSelect == 8) { etatCourant = 15; }
                if ((kDown & KEY_A) && paramSelect == 9) { etatCourant = 8; appManagerCursor = 0; appMgrScroll = 0; }
                if ((kDown & KEY_A) && paramSelect == 10) {
                    mode = FOCUS_HAUT; jeuSelectionne = 0; optionBasSelectionnee = -1; scrollX = 0.0f; curseurX = 20.0f;
                    paramSelect = 0; etatCourant = 0;
                }
            }
            if (etatCourant == 8) {
                if (kDown & (KEY_UP | KEY_CPAD_UP)) { if (appManagerCursor > 0) appManagerCursor--; if (appManagerCursor < appMgrScroll) appMgrScroll = appManagerCursor; }
                if (kDown & (KEY_DOWN | KEY_CPAD_DOWN)) { if (appManagerCursor < nbJeuxTotal - 1) appManagerCursor++; if (appManagerCursor >= appMgrScroll + 8) appMgrScroll = appManagerCursor - 7; }
                if (kDown & (KEY_LEFT | KEY_RIGHT | KEY_CPAD_LEFT | KEY_CPAD_RIGHT | KEY_A)) appVisible[appManagerCursor] = !appVisible[appManagerCursor];
            }
            if (etatCourant == 15) {
                if (kDown & KEY_B) etatCourant = 3;
            }
            if (etatCourant == 9) {
                if (navPage == 0) {
                    if (kDown & (KEY_A | KEY_TOUCH)) {
                        static SwkbdState swkbd; char urlSaisie[128]; swkbdInit(&swkbd, SWKBD_TYPE_NORMAL, 2, -1);
                        swkbdSetHintText(&swkbd, "https://...");
                        swkbdSetInitialText(&swkbd, urlActuelle);
                        swkbdInputText(&swkbd, urlSaisie, sizeof(urlSaisie));
                        if (strlen(urlSaisie) > 0) copierChaineSure(urlActuelle, sizeof(urlActuelle), urlSaisie);
                        Result r = httpTelechargerPage(urlActuelle, pageBuffer, sizeof(pageBuffer), &dernierStatutHttp, urlActuelle, sizeof(urlActuelle));
                        browserErreur = R_FAILED(r);
                        browserScroll = 0; navPage = 1;
                    }
                } else if (navPage == 1) {
                    if (kDown & (KEY_DOWN | KEY_CPAD_DOWN)) browserScroll += 500;
                    if (kDown & (KEY_UP | KEY_CPAD_UP)) { browserScroll -= 500; if (browserScroll < 0) browserScroll = 0; }
                    if (kDown & KEY_A) navPage = 0;
                }
            }
            if (etatCourant == 12) {
                if (kDown & (KEY_RIGHT | KEY_CPAD_RIGHT)) if ((photoCursor % 3) < 2) photoCursor++;
                if (kDown & (KEY_LEFT | KEY_CPAD_LEFT)) if ((photoCursor % 3) > 0) photoCursor--;
                if (kDown & (KEY_DOWN | KEY_CPAD_DOWN)) if (photoCursor + 3 < NB_PHOTOS_DEMO) photoCursor += 3;
                if (kDown & (KEY_UP | KEY_CPAD_UP)) if (photoCursor - 3 >= 0) photoCursor -= 3;
                if (kDown & KEY_A) photoPleinEcran = !photoPleinEcran;
                if ((kDown & KEY_B) && photoPleinEcran) photoPleinEcran = false;
                if ((kDown & KEY_TOUCH) && !photoPleinEcran) {
                    for (int i = 0; i < NB_PHOTOS_DEMO; i++) {
                        int col = i % 3, row = i / 3;
                        float cx = photoGridX + col * (photoCellSize + photoCellGap);
                        float cy = photoGridY + row * (photoCellSize + photoCellGap);
                        if (touch.px >= cx && touch.px <= cx + photoCellSize && touch.py >= cy && touch.py <= cy + photoCellSize) { photoCursor = i; break; }
                    }
                }
            }
            if (etatCourant == 6) {
                if (kDown & (KEY_UP | KEY_CPAD_UP)) if (powerCursor > 0) powerCursor--;
                if (kDown & (KEY_DOWN | KEY_CPAD_DOWN)) if (powerCursor < 2) powerCursor++;
                if (kDown & KEY_A) {
                    if (powerCursor == 0) { etatCourant = 14; }
                    else if (powerCursor == 1) {
                        mode = FOCUS_HAUT; jeuSelectionne = 0; optionBasSelectionnee = -1; scrollX = 0.0f; curseurX = 20.0f;
                        etatCourant = 0;
                    } else { break; }
                }
            }
            if (etatCourant == 14) {
                if (kDown != 0) etatCourant = 0;
            }
        }

        appliquerTheme(themeIndex, &themeSombre);

        u8 niveauBatterie = 0; PTMU_GetBatteryLevel(&niveauBatterie); u8 pourcentageBat = (niveauBatterie * 100) / 5;
        u32 statutWifi = 0; ACU_GetWifiStatus(&statutWifi); time_t tSec = time(NULL); struct tm* horloge = localtime(&tSec);
        char chaineHeure[16]; snprintf(chaineHeure, sizeof(chaineHeure), "%02d:%02d", horloge->tm_hour, horloge->tm_min);
        if ((kDown & KEY_START) && !enConfigInitiale) break;

        float sizeTop = 110.0f; float spacingTop = 20.0f; float targetCurseurX = 20.0f + (jeuSelectionne * (sizeTop + spacingTop));
        float limiteDroite = 400.0f - sizeTop - 20.0f; float targetScroll = 0; if (targetCurseurX > limiteDroite) targetScroll = limiteDroite - targetCurseurX;
        curseurX += (targetCurseurX - curseurX) * 0.2f; scrollX += (targetScroll - scrollX) * 0.1f;
        float temps = (float)osGetTime() / 150.0f; float facteurCouleur = (sinf(temps) + 1.0f) / 2.0f;
        u32 couleurFocusAnimee = C2D_Color32((u8)(facteurCouleur * 30), (u8)(70 + facteurCouleur * 160), (u8)(140 + facteurCouleur * 115), 0xFF);
        u32 couleurTitreAppBleu = C2D_Color32(0x2B, 0x8A, 0xF5, 0xFF); 

        // Couleur d'accent de l'ecran Youtube (rouge, en reference au logo).
        u32 couleurAccentYt = C2D_Color32(0xFF, 0x00, 0x00, 0xFF);

        C3D_FrameBegin(C3D_FRAME_SYNCDRAW); C2D_TextBufClear(textBuffer); C2D_SceneBegin(top);
        if (etatCourant == 9 || etatCourant == 2 || etatCourant == 5) C2D_TargetClear(top, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
        else if (etatCourant == 100) C2D_TargetClear(top, C2D_Color32(0x10, 0x15, 0x20, 0xFF));
        else if (etatCourant == 14) C2D_TargetClear(top, C2D_Color32(0x00, 0x00, 0x00, 0xFF));
        else if (etatCourant == 17) C2D_TargetClear(top, C2D_Color32(0x0F, 0x0F, 0x0F, 0xFF));
        else C2D_TargetClear(top, themeSombre.bg_top);

        if (enConfigInitiale) {
            // Le setup suit le theme choisi par defaut (clair au premier lancement) :
            // le fond et le texte s'adaptent automatiquement (texte blanc sur fond
            // sombre, texte noir sur fond clair) via themeSombre, comme partout
            // ailleurs dans l'appli -- pas de couleurs figees.
            u32 couleurTexteSetup = themeSombre.text_main;
            u32 couleurPilleFond = themeSombre.card_bg;
            float centreXSetup = 200.0f;

            char titreSetup[32]; snprintf(titreSetup, sizeof(titreSetup), "Horizon CTR");
            C2D_Text txtTitreSetup; C2D_TextParse(&txtTitreSetup, textBuffer, titreSetup); C2D_TextOptimize(&txtTitreSetup);
            C2D_DrawText(&txtTitreSetup, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, 40.0f, 0.5f, 0.62f, 0.62f, couleurTexteSetup);

            const char* sousTitresFr[5] = { "Langue", "Profil", "Confidentialite", "Preparation", "Termine" };
            const char* sousTitresEn[5] = { "Language", "Profile", "Privacy", "Preparing", "Done" };
            const char* sousTitreSetup = isFrench ? sousTitresFr[setupEtape] : sousTitresEn[setupEtape];
            C2D_Text txtSousTitre; C2D_TextParse(&txtSousTitre, textBuffer, sousTitreSetup); C2D_TextOptimize(&txtSousTitre);
            C2D_DrawText(&txtSousTitre, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, 62.0f, 0.5f, 0.36f, 0.36f, couleurFocusAnimee);

            // Petite barre d'etapes (1 a 5) pour se reperer dans le setup.
            for (int p = 0; p < 5; p++) {
                float px = centreXSetup - 48.0f + p * 24.0f, py = 78.0f;
                bool fait = (p < setupEtape); bool actif = (p == setupEtape);
                dessinerCercleParametrique(px, py, actif ? 5.0f : 3.5f, fait ? C2D_Color32(0x00, 0xC8, 0x53, 0xFF) : (actif ? couleurFocusAnimee : couleurPilleFond), 0.5f);
            }

            if (etatCourant == 20) {
                // ---- Etape 1 : selection de la langue ----
                const char* libellesLangue[3] = { "English", "Français (France)", "Français (Canada)" };
                float lw = 220.0f, lh = 32.0f, gap = 8.0f;
                float ly0 = 88.0f;
                float lx = centreXSetup - lw / 2.0f;
                for (int i = 0; i < 3; i++) {
                    float ly = ly0 + i * (lh + gap);
                    if (i == langueIndex) dessinerContourArrondi(lx - 3.0f, ly - 3.0f, lw + 6.0f, lh + 6.0f, 12.0f, 3.0f, 0.46f, couleurFocusAnimee, couleurPilleFond);
                    else dessinerRectArrondi(lx, ly, lw, lh, 10.0f, 0.5f, couleurPilleFond);
                    C2D_Text txtLangue; C2D_TextParse(&txtLangue, textBuffer, libellesLangue[i]); C2D_TextOptimize(&txtLangue);
                    C2D_DrawText(&txtLangue, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, ly + lh * 0.66f, 0.55f, 0.36f, 0.36f, couleurTexteSetup);
                }

                char hintLang[64]; snprintf(hintLang, sizeof(hintLang), isFrench ? "Haut/Bas pour changer -- (A) valider" : "Up/Down to change -- (A) confirm");
                C2D_Text txtHintLang; C2D_TextParse(&txtHintLang, textBuffer, hintLang); C2D_TextOptimize(&txtHintLang);
                C2D_DrawText(&txtHintLang, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, 232.0f, 0.5f, 0.28f, 0.28f, couleurTexteSetup);
            } else if (etatCourant == 21) {
                // ---- Etape 2 : creation du profil (pseudo + avatar) ----
                float pw = 220.0f, ph = 42.0f, py = 96.0f;
                float px = centreXSetup - pw / 2.0f;
                if (setupProfilFocus == 0) dessinerContourArrondi(px - 3.0f, py - 3.0f, pw + 6.0f, ph + 6.0f, 15.0f, 3.0f, 0.46f, couleurFocusAnimee, couleurPilleFond);
                else dessinerRectArrondi(px, py, pw, ph, 12.0f, 0.5f, couleurPilleFond);
                C2D_Text txtPseudoActuel; C2D_TextParse(&txtPseudoActuel, textBuffer, pseudoUtilisateur); C2D_TextOptimize(&txtPseudoActuel);
                C2D_DrawText(&txtPseudoActuel, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, py + ph * 0.64f, 0.55f, 0.44f, 0.44f, couleurTexteSetup);

                float avX = centreXSetup, avY = 168.0f, avR = 28.0f;
                if (setupProfilFocus == 1) dessinerCercleParametrique(avX, avY, avR + 5.0f, couleurFocusAnimee, 0.48f);
                dessinerCercleParametrique(avX, avY, avR, couleursIcone[iconeCouleurIndex], 0.5f);
                for (int c = 0; c < 3; c++) {
                    float pxc = centreXSetup - 50.0f + c * 50.0f, pyc = 204.0f;
                    if (c == iconeCouleurIndex) dessinerCercleParametrique(pxc, pyc, 11.0f, couleurTexteSetup, 0.51f);
                    dessinerCercleParametrique(pxc, pyc, 8.0f, couleursIcone[c], 0.52f);
                }

                char hintProfil[80]; snprintf(hintProfil, sizeof(hintProfil), isFrench ? "Haut/Bas : champ -- (A) modifier -- (Y) suivant" : "Up/Down: field -- (A) edit -- (Y) next");
                C2D_Text txtHintProfil; C2D_TextParse(&txtHintProfil, textBuffer, hintProfil); C2D_TextOptimize(&txtHintProfil);
                C2D_DrawText(&txtHintProfil, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, 226.0f, 0.5f, 0.28f, 0.28f, couleurTexteSetup);
            } else if (etatCourant == 22) {
                // ---- Etape 3 : conditions de confidentialite ----
                dessinerRectArrondi(24.0f, 90.0f, 352.0f, 116.0f, 14.0f, 0.48f, couleurPilleFond);
                char corps[512];
                snprintf(corps, sizeof(corps), isFrench ?
                    "Toutes vos donnees (pseudo, preferences)\nsont stockees uniquement sur cette carte SD,\ndans %s.\nAucune donnee n'est envoyee sur internet\npar ce menu (l'ecran Youtube se contente\nde joindre l'URL que vous saisissez)." :
                    "All your data (username, preferences) is\nstored only on this SD card, in %s.\nNo data is sent over the internet by this\nmenu (the Youtube screen only reaches\nthe URL you type in).", CONFIG_PATH);
                C2D_Text txtCorps; C2D_TextParse(&txtCorps, textBuffer, corps); C2D_TextOptimize(&txtCorps);
                C2D_DrawText(&txtCorps, C2D_AtBaseline, 36.0f, 114.0f, 0.5f, 0.36f, 0.36f, couleurTexteSetup);

                char hintPrivacy[80]; snprintf(hintPrivacy, sizeof(hintPrivacy), isFrench ? "(A) J'accepte et je continue (obligatoire)" : "(A) I accept and continue (mandatory)");
                C2D_Text txtHintPrivacy; C2D_TextParse(&txtHintPrivacy, textBuffer, hintPrivacy); C2D_TextOptimize(&txtHintPrivacy);
                C2D_DrawText(&txtHintPrivacy, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, 222.0f, 0.5f, 0.30f, 0.30f, couleurTexteSetup);
            } else if (etatCourant == 23) {
                // ---- Etape 4 : preparation du menu (progression automatique) ----
                float barreX = 60.0f, barreY = 150.0f, barreW = 280.0f, barreH = 18.0f;
                dessinerRectArrondi(barreX, barreY, barreW, barreH, 9.0f, 0.48f, couleurPilleFond);
                float ratio = (float)setupPreparationCompteur / 150.0f; if (ratio > 1.0f) ratio = 1.0f;
                if (ratio > 0.02f) dessinerRectArrondi(barreX, barreY, barreW * ratio, barreH, 9.0f, 0.49f, couleurFocusAnimee);

                char msgPrepa[64]; snprintf(msgPrepa, sizeof(msgPrepa), isFrench ? "Preparation du menu..." : "Preparing the menu...");
                C2D_Text txtMsgPrepa; C2D_TextParse(&txtMsgPrepa, textBuffer, msgPrepa); C2D_TextOptimize(&txtMsgPrepa);
                C2D_DrawText(&txtMsgPrepa, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, barreY - 16.0f, 0.5f, 0.40f, 0.40f, couleurTexteSetup);

                char pourcentPrepa[16]; snprintf(pourcentPrepa, sizeof(pourcentPrepa), "%d%%", (int)(ratio * 100.0f));
                C2D_Text txtPourcentPrepa; C2D_TextParse(&txtPourcentPrepa, textBuffer, pourcentPrepa); C2D_TextOptimize(&txtPourcentPrepa);
                C2D_DrawText(&txtPourcentPrepa, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, barreY + barreH + 20.0f, 0.5f, 0.32f, 0.32f, couleurTexteSetup);
            } else if (etatCourant == 24) {
                // ---- Etape 5 : fini ----
                if (checkImgLoaded) {
                    C2D_Image imgCheck = C2D_SpriteSheetGetImage(checkSheet, 0);
                    float tailleCheck = 68.0f;
                    float scaleX = tailleCheck / imgCheck.subtex->width; float scaleY = tailleCheck / imgCheck.subtex->height;
                    C2D_DrawImageAt(imgCheck, centreXSetup - tailleCheck / 2.0f, 111.0f, 0.5f, NULL, scaleX, scaleY);
                } else {
                    dessinerCercleParametrique(centreXSetup, 145.0f, 34.0f, C2D_Color32(0x00, 0xC8, 0x53, 0xFF), 0.5f);
                    C2D_DrawTriangle(centreXSetup - 14.0f, 145.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), centreXSetup - 4.0f, 158.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), centreXSetup + 18.0f, 130.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.51f);
                }

                char msgFini[64]; snprintf(msgFini, sizeof(msgFini), isFrench ? "Tout est pret !" : "All set!");
                C2D_Text txtMsgFini; C2D_TextParse(&txtMsgFini, textBuffer, msgFini); C2D_TextOptimize(&txtMsgFini);
                C2D_DrawText(&txtMsgFini, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, 195.0f, 0.5f, 0.44f, 0.44f, couleurTexteSetup);

                char hintFini[64]; snprintf(hintFini, sizeof(hintFini), isFrench ? "(A) Ouvrir le menu" : "(A) Open the menu");
                C2D_Text txtHintFini; C2D_TextParse(&txtHintFini, textBuffer, hintFini); C2D_TextOptimize(&txtHintFini);
                C2D_DrawText(&txtHintFini, C2D_AtBaseline | C2D_AlignCenter, centreXSetup, 222.0f, 0.5f, 0.30f, 0.30f, couleurTexteSetup);
            }
        } else if (etatCourant == 0) {
            float profX = 25.0f, profY = 25.0f, profRad = 11.0f; if (mode == FOCUS_PROFIL) dessinerCercleParametrique(profX, profY, profRad + 3.0f, couleurFocusAnimee, 0.45f);
            dessinerCercleParametrique(profX, profY, profRad, couleursIcone[iconeCouleurIndex], 0.5f);
            C2D_Text txtUser; C2D_TextParse(&txtUser, textBuffer, pseudoUtilisateur); C2D_TextOptimize(&txtUser); C2D_DrawText(&txtUser, C2D_AtBaseline, profX + 18.0f, profY + 5.0f, 0.5f, 0.5f, 0.5f, themeSombre.text_main);

            float baseStatutX = 385.0f; float statutY = 15.0f;
            float battW = 20.0f, battH = 10.0f, battNubW = 2.0f, battNubH = 4.0f;
            float battX = baseStatutX - battW - battNubW;
            dessinerRectArrondi(battX, statutY, battW, battH, 2.0f, 0.5f, themeSombre.text_main);
            C2D_DrawRectSolid(battX + battW - 1.0f, statutY + (battH - battNubH) / 2.0f, 0.51f, battNubW + 1.0f, battNubH, themeSombre.text_main);
            float battPad = 2.2f;
            float largeurEnergie = (battW - battPad * 2.0f) * (pourcentageBat / 100.0f);
            u32 couleurBatterie = pourcentageBat <= 20 ? C2D_Color32(0xE0, 0x30, 0x30, 0xFF) : C2D_Color32(0x00, 0xC8, 0x53, 0xFF);
            C2D_DrawRectSolid(battX + battPad, statutY + battPad, 0.52f, largeurEnergie, battH - battPad * 2.0f, couleurBatterie);

            char buffetBat[16]; snprintf(buffetBat, sizeof(buffetBat), "%d%%", pourcentageBat); C2D_Text txtBat; C2D_TextParse(&txtBat, textBuffer, buffetBat); C2D_TextOptimize(&txtBat); C2D_DrawText(&txtBat, C2D_AtBaseline, baseStatutX - 60.0f, statutY + 10.0f, 0.5f, 0.45f, 0.45f, themeSombre.text_main);
            float wifiX = baseStatutX - 90.0f; if (statutWifi > 0) { C2D_DrawRectSolid(wifiX, statutY + 7.0f, 0.5f, 3.0f, 3.0f, themeSombre.text_main); C2D_DrawRectSolid(wifiX + 4.0f, statutY + 4.0f, 0.5f, 3.0f, 6.0f, themeSombre.text_main); C2D_DrawRectSolid(wifiX + 8.0f, statutY, 0.5f, 3.0f, 10.0f, themeSombre.text_main); } else { C2D_DrawRectSolid(wifiX, statutY + 8.0f, 0.5f, 11.0f, 2.0f, C2D_Color32(0xD5, 0x00, 0x00, 0xFF)); }
            C2D_Text txtHeure; C2D_TextParse(&txtHeure, textBuffer, chaineHeure); C2D_TextOptimize(&txtHeure); C2D_DrawText(&txtHeure, C2D_AtBaseline, baseStatutX - 145.0f, statutY + 10.0f, 0.5f, 0.45f, 0.45f, themeSombre.text_main);

            float startYTop = 88.0f;
            float xFocusTitre = scrollX + curseurX;
            if (mode == FOCUS_HAUT && appVisible[jeuSelectionne]) {
                char bufTitreCart[80];
                const char* titreAffiche = NULL;
                if (jeuSelectionne == 0) {
                    snprintf(bufTitreCart, sizeof(bufTitreCart), "%s", cartInsereActuel ? cartNomAffiche : (isFrench ? "Aucune cartouche" : "No cartridge"));
                    titreAffiche = bufTitreCart;
                } else if (jeuSelectionne >= NB_JEUX_FIXES) {
                    int k = jeuSelectionne - NB_JEUX_FIXES;
                    titreAffiche = (k < nbAppsAuto) ? appsAuto[k].nom : "?";
                } else {
                    titreAffiche = nomsApplications[jeuSelectionne];
                }
                if (titreAffiche != NULL) {
                    C2D_Text txtTitreJeu; C2D_TextParse(&txtTitreJeu, textBuffer, titreAffiche); C2D_TextOptimize(&txtTitreJeu);
                    C2D_DrawText(&txtTitreJeu, C2D_AtBaseline, xFocusTitre, startYTop - 32.0f, 0.5f, 0.5f, 0.5f, couleurTitreAppBleu);
                }
            }
            for (int i = 0; i < nbJeuxTotal; i++) {
                float x = scrollX + 20.0f + i * (sizeTop + spacingTop);
                bool estFocus = (mode == FOCUS_HAUT && i == jeuSelectionne);

                float tailleCible = estFocus ? sizeTop * 1.18f : sizeTop;
                tailleAnimHaut[i] += (tailleCible - tailleAnimHaut[i]) * 0.18f;
                float tailleAff = tailleAnimHaut[i];

                float decalage = (tailleAff - sizeTop) / 2.0f;
                float xAff = x - decalage;
                float yAff = startYTop - decalage - (estFocus ? 6.0f : 0.0f);
                float rayonCoin = 18.0f;

                if (estFocus) {
                    float epaisseurContour = 5.0f;
                    dessinerRectArrondi(xAff - epaisseurContour, yAff - epaisseurContour, tailleAff + epaisseurContour * 2.0f, tailleAff + epaisseurContour * 2.0f, rayonCoin + epaisseurContour, 0.42f, couleurFocusAnimee);
                }

                if (i == 0 && appVisible[i]) {
                    dessinerRectArrondi(xAff, yAff, tailleAff, tailleAff, rayonCoin, 0.5f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
                    if (cartInsereActuel && cartIconeChargee) {
                        float tailleIcone = tailleAff * 0.82f;
                        float scaleX = tailleIcone / cartIconeImage.subtex->width;
                        float scaleY = tailleIcone / cartIconeImage.subtex->height;
                        float offsetX = (tailleAff - tailleIcone) / 2.0f, offsetY = (tailleAff - tailleIcone) / 2.0f;
                        C2D_DrawImageAt(cartIconeImage, xAff + offsetX, yAff + offsetY, 0.55f, NULL, scaleX, scaleY);
                        arrondirCoinsImage(xAff + offsetX, yAff + offsetY, tailleIcone, 10.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.56f);
                    } else if (cartInsereActuel) {
                        dessinerRectArrondi(xAff + tailleAff * 0.28f, yAff + tailleAff * 0.18f, tailleAff * 0.44f, tailleAff * 0.64f, 6.0f, 0.55f, C2D_Color32(0x60, 0x63, 0x68, 0xFF));
                    } else {
                        dessinerRectArrondi(xAff + tailleAff * 0.28f, yAff + tailleAff * 0.18f, tailleAff * 0.44f, tailleAff * 0.64f, 6.0f, 0.55f, C2D_Color32(0xC5, 0xC5, 0xC5, 0xFF));
                    }
                } else if (i == 1 && appVisible[i]) {
                    dessinerRectArrondi(xAff, yAff, tailleAff, tailleAff, rayonCoin, 0.5f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
                    if (browserImgLoaded) {
                        C2D_Image img = C2D_SpriteSheetGetImage(browserSheet, 0);
                        float tailleIcone = tailleAff * 0.78f;
                        float scaleX = tailleIcone / img.subtex->width; float scaleY = tailleIcone / img.subtex->height;
                        float offsetX = (tailleAff - tailleIcone) / 2.0f; float offsetY = (tailleAff - tailleIcone) / 2.0f;
                        C2D_DrawImageAt(img, xAff + offsetX, yAff + offsetY, 0.55f, NULL, scaleX, scaleY);
                        arrondirCoinsImage(xAff + offsetX, yAff + offsetY, tailleIcone, 10.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.56f);
                    }
                } else if (i == 2 && appVisible[i]) {
                    dessinerRectArrondi(xAff, yAff, tailleAff, tailleAff, rayonCoin, 0.5f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
                    if (fbiImgLoaded) {
                        C2D_Image img = C2D_SpriteSheetGetImage(fbiSheet, 0);
                        float tailleIcone = tailleAff * 0.78f;
                        float scaleX = tailleIcone / img.subtex->width; float scaleY = tailleIcone / img.subtex->height;
                        float offsetX = (tailleAff - tailleIcone) / 2.0f; float offsetY = (tailleAff - tailleIcone) / 2.0f;
                        C2D_DrawImageAt(img, xAff + offsetX, yAff + offsetY, 0.55f, NULL, scaleX, scaleY);
                        arrondirCoinsImage(xAff + offsetX, yAff + offsetY, tailleIcone, 10.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.56f);
                    }
                } else if (i == 3 && appVisible[i]) {
                    if (hbImgLoaded) {
                        C2D_Image img = C2D_SpriteSheetGetImage(hbSheet, 0);
                        float scaleX = tailleAff / img.subtex->width; float scaleY = tailleAff / img.subtex->height;
                        C2D_DrawImageAt(img, xAff, yAff, 0.55f, NULL, scaleX, scaleY);
                        u32 couleurCoinMasque = estFocus ? couleurFocusAnimee : themeSombre.bg_top;
                        dessinerMasqueCoinsArrondis(xAff, yAff, tailleAff, tailleAff, rayonCoin, 0.56f, couleurCoinMasque);
                    } else {
                        dessinerRectArrondi(xAff, yAff, tailleAff, tailleAff, rayonCoin, 0.5f, themeSombre.card_bg);
                    }
                } else if (i == 4 && appVisible[i]) {
                    // Youtube : tuile bordee de rouge, avec le logo (11.t3x) au
                    // centre sur un fond blanc, à la maniere d'une icone d'app.
                    dessinerRectArrondi(xAff, yAff, tailleAff, tailleAff, rayonCoin, 0.5f, couleurAccentYt);
                    float epaisseurBordYt = tailleAff * 0.035f;
                    dessinerRectArrondi(xAff + epaisseurBordYt, yAff + epaisseurBordYt, tailleAff - epaisseurBordYt * 2.0f, tailleAff - epaisseurBordYt * 2.0f, rayonCoin - epaisseurBordYt, 0.51f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
                    if (ytImgLoaded) {
                        C2D_Image img = C2D_SpriteSheetGetImage(ytSheet, 0);
                        float tailleIcone = tailleAff * 0.72f;
                        float scaleX = tailleIcone / img.subtex->width; float scaleY = tailleIcone / img.subtex->height;
                        float offsetX = (tailleAff - tailleIcone) / 2.0f; float offsetY = (tailleAff - tailleIcone) / 2.0f;
                        C2D_DrawImageAt(img, xAff + offsetX, yAff + offsetY, 0.55f, NULL, scaleX, scaleY);
                        arrondirCoinsImage(xAff + offsetX, yAff + offsetY, tailleIcone, 10.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.56f);
                    }
                } else if (i >= NB_JEUX_FIXES && appVisible[i]) {
                    int k = i - NB_JEUX_FIXES;
                    dessinerRectArrondi(xAff, yAff, tailleAff, tailleAff, rayonCoin, 0.5f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
                    if (k < nbAppsAuto && appsAuto[k].iconeChargee) {
                        float tailleIcone = tailleAff * 0.82f;
                        float scaleX = tailleIcone / appsAuto[k].iconeImage.subtex->width;
                        float scaleY = tailleIcone / appsAuto[k].iconeImage.subtex->height;
                        float offsetX = (tailleAff - tailleIcone) / 2.0f, offsetY = (tailleAff - tailleIcone) / 2.0f;
                        C2D_DrawImageAt(appsAuto[k].iconeImage, xAff + offsetX, yAff + offsetY, 0.55f, NULL, scaleX, scaleY);
                        arrondirCoinsImage(xAff + offsetX, yAff + offsetY, tailleIcone, 10.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.56f);
                    } else {
                        dessinerRectArrondi(xAff + tailleAff * 0.28f, yAff + tailleAff * 0.18f, tailleAff * 0.44f, tailleAff * 0.64f, 6.0f, 0.55f, C2D_Color32(0xC5, 0xC5, 0xC5, 0xFF));
                    }
                } else {
                    dessinerRectArrondi(xAff, yAff, tailleAff, tailleAff, rayonCoin, 0.5f, themeSombre.card_bg);
                }
            }
        } else if (etatCourant == 2) {
            dessinerPageWeb(textBuffer, "https://hshop.erista.me", isFrench ? "Boutique Homebrew" : "Homebrew Store", isFrench ? "Connexion au serveur hshop.erista.me..." : "Connecting to hshop.erista.me...", C2D_Color32(0xFF, 0x8A, 0x00, 0xFF));
        } else if (etatCourant == 5) {
            dessinerPageWeb(textBuffer, "https://miiverse.projectrose.cafe/?locale.lang=fr-FR", "Miiverse", isFrench ? "Connexion au reseau Miiverse..." : "Connecting to Miiverse...", C2D_Color32(0x00, 0xA0, 0x50, 0xFF));
        } else if (etatCourant == 9) {
            if (navPage == 0) {
                dessinerRectArrondi(20.0f, 18.0f, 360.0f, 26.0f, 13.0f, 0.5f, C2D_Color32(0xEC, 0xEC, 0xEC, 0xFF));
                C2D_Text txtUrl2; C2D_TextParse(&txtUrl2, textBuffer, urlActuelle); C2D_TextOptimize(&txtUrl2);
                C2D_DrawText(&txtUrl2, C2D_AtBaseline, 32.0f, 35.0f, 0.55f, 0.42f, 0.42f, C2D_Color32(0x40, 0x40, 0x40, 0xFF));
                char instr[128]; snprintf(instr, sizeof(instr), isFrench ? "Appuyez sur (A) pour saisir une adresse\net charger la page." : "Press (A) to enter an address\nand load the page.");
                C2D_Text txtInstr; C2D_TextParse(&txtInstr, textBuffer, instr); C2D_TextOptimize(&txtInstr);
                C2D_DrawText(&txtInstr, C2D_AtBaseline, 32.0f, 90.0f, 0.55f, 0.5f, 0.5f, C2D_Color32(0x1B, 0x1C, 0x1E, 0xFF));
            } else {
                char entete[64]; snprintf(entete, sizeof(entete), browserErreur ? (isFrench ? "Echec de connexion" : "Connection failed") : "HTTP %lu", (unsigned long)dernierStatutHttp);
                C2D_Text txtEntete; C2D_TextParse(&txtEntete, textBuffer, entete); C2D_TextOptimize(&txtEntete);
                C2D_DrawText(&txtEntete, C2D_AtBaseline, 20.0f, 22.0f, 0.5f, 0.5f, 0.5f, browserErreur ? C2D_Color32(0xD5, 0x00, 0x00, 0xFF) : C2D_Color32(0x00, 0x90, 0x40, 0xFF));

                char affichage[900]; formaterPourAffichage(pageBuffer, browserScroll, affichage, sizeof(affichage));
                C2D_Text txtPage; C2D_TextParse(&txtPage, textBuffer, affichage); C2D_TextOptimize(&txtPage);
                C2D_DrawText(&txtPage, C2D_AtBaseline, 20.0f, 40.0f, 0.5f, 0.34f, 0.34f, C2D_Color32(0x1B, 0x1C, 0x1E, 0xFF));
            }
        } else if (etatCourant == 17) {
            // ===================== YOUTUBE (ecran du haut) =====================
            // Ecran "lecteur" factice : fonctionne uniquement via une URL saisie
            // manuellement. Cadre rouge façon Youtube, logo au centre, bouton
            // play, URL affichee, et statut (prete / injoignable / en attente).
            float bordX = 6.0f, bordY = 6.0f, bordW = 400.0f - 12.0f, bordH = 240.0f - 12.0f, bordR = 16.0f, epaisBord = 4.0f;
            dessinerContourArrondi(bordX, bordY, bordW, bordH, bordR, epaisBord, 0.20f, couleurAccentYt, C2D_Color32(0x0A, 0x0A, 0x0A, 0xFF));

            float centreX = bordX + bordW / 2.0f;

            if (ytImgLoaded) {
                float tailleLogo = 56.0f;
                float plaqueTaille = tailleLogo + 20.0f;
                dessinerRectArrondi(centreX - plaqueTaille / 2.0f, bordY + 22.0f - 10.0f, plaqueTaille, plaqueTaille, 14.0f, 0.54f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
                C2D_Image img = C2D_SpriteSheetGetImage(ytSheet, 0);
                float scaleX = tailleLogo / img.subtex->width; float scaleY = tailleLogo / img.subtex->height;
                C2D_DrawImageAt(img, centreX - tailleLogo / 2.0f, bordY + 22.0f, 0.55f, NULL, scaleX, scaleY);
            } else {
                dessinerRectArrondi(centreX - 40.0f, bordY + 30.0f, 80.0f, 56.0f, 12.0f, 0.5f, couleurAccentYt);
                C2D_DrawTriangle(centreX - 8.0f, bordY + 46.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), centreX - 8.0f, bordY + 72.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), centreX + 14.0f, bordY + 59.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.55f);
            }

            char titreYt[64]; snprintf(titreYt, sizeof(titreYt), "%s -- %s", APP_NAME, "Youtube");
            C2D_Text txtTitreYt; C2D_TextParse(&txtTitreYt, textBuffer, titreYt); C2D_TextOptimize(&txtTitreYt);
            C2D_DrawText(&txtTitreYt, C2D_AtBaseline | C2D_AlignCenter, centreX, bordY + 100.0f, 0.55f, 0.36f, 0.36f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));

            const char* urlAffichee = (strlen(ytUrlActuelle) > 0) ? ytLibelleUrl(ytUrlActuelle) : (isFrench ? "(aucune URL saisie)" : "(no URL entered)");
            dessinerRectArrondi(bordX + epaisBord + 20.0f, bordY + 120.0f, bordW - epaisBord * 2.0f - 40.0f, 24.0f, 8.0f, 0.5f, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
            C2D_Text txtUrlYt; C2D_TextParse(&txtUrlYt, textBuffer, urlAffichee); C2D_TextOptimize(&txtUrlYt);
            C2D_DrawText(&txtUrlYt, C2D_AtBaseline | C2D_AlignCenter, centreX, bordY + 136.0f, 0.55f, 0.30f, 0.30f, C2D_Color32(0xC0, 0xC0, 0xC0, 0xFF));

            char statutYt[80];
            if (strlen(ytUrlActuelle) == 0) snprintf(statutYt, sizeof(statutYt), isFrench ? "En attente d'une URL" : "Waiting for a URL");
            else if (ytUrlValide) snprintf(statutYt, sizeof(statutYt), "%s (HTTP %lu)", ytTitrePage, (unsigned long)ytDernierStatutHttp);
            else snprintf(statutYt, sizeof(statutYt), "%s", ytTitrePage);
            C2D_Text txtStatutYt; C2D_TextParse(&txtStatutYt, textBuffer, statutYt); C2D_TextOptimize(&txtStatutYt);
            C2D_DrawText(&txtStatutYt, C2D_AtBaseline | C2D_AlignCenter, centreX, bordY + 165.0f, 0.55f, 0.32f, 0.32f, ytUrlValide ? C2D_Color32(0x00, 0xC8, 0x53, 0xFF) : (strlen(ytUrlActuelle) > 0 ? C2D_Color32(0xD5, 0x30, 0x30, 0xFF) : C2D_Color32(0x90, 0x90, 0x90, 0xFF)));

            if (ytLectureEnCours) {
                dessinerCercleParametrique(centreX, bordY + 195.0f, 16.0f, couleurAccentYt, 0.5f);
                C2D_DrawTriangle(centreX - 5.0f, bordY + 188.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), centreX - 5.0f, bordY + 202.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), centreX + 8.0f, bordY + 195.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.55f);
            }
        } else if (etatCourant == 3) {
            C2D_Text txtTitreParams; C2D_TextParse(&txtTitreParams, textBuffer, isFrench ? "Parametres systeme" : "System Settings"); C2D_TextOptimize(&txtTitreParams);
            C2D_DrawText(&txtTitreParams, C2D_AtBaseline, 22.0f, 26.0f, 0.5f, 0.55f, 0.55f, themeSombre.text_main);

            const char* libellesFr[12] = { "Parametres systeme", "Assistance", "Theme de l'interface", "Mode avion", "Audio Bluetooth", "Verrouillage ecran", "Controle parental", "Langue du systeme", "Gestion des donnees", "Gestion des applications", "Reinitialiser le launcher" };
            const char* libellesEn[12] = { "System Settings", "Support", "Interface Theme", "Flight Mode", "Bluetooth Audio", "Screenlock", "Parental Controls", "System Language", "Data Management", "Application Management", "Reset launcher" };
            const char** libelles = isFrench ? libellesFr : libellesEn;

            bool paramDisponible[12] = { false, false, true, false, false, false, false, true, true, true, true };

            char valeurTheme[24]; snprintf(valeurTheme, sizeof(valeurTheme), "%s", isFrench ? nomsThemeFr[themeIndex] : nomsThemeEn[themeIndex]);
            char valeurLangue[24];
            if (langueIndex == 0) snprintf(valeurLangue, sizeof(valeurLangue), "ENGLISH");
            else if (langueIndex == 2) snprintf(valeurLangue, sizeof(valeurLangue), "FR (CANADA)");
            else snprintf(valeurLangue, sizeof(valeurLangue), "FR (FRANCE)");
            const char* nonDispo = isFrench ? "NON DISPONIBLE" : "NOT AVAILABLE";
            const char* valeurs[12] = { nonDispo, nonDispo, valeurTheme, nonDispo, nonDispo, nonDispo, nonDispo, valeurLangue, NULL, NULL, NULL };

            float rowX = 20.0f; float rowW = 360.0f; float rowH = 17.0f; float rowGap = 2.0f; float rowY = 36.0f;
            for (int i = 0; i < 11; i++) {
                float y = rowY + i * (rowH + rowGap);
                bool estSelect = (paramSelect == i);
                u32 couleurRow = estSelect ? couleurFocusAnimee : themeSombre.card_bg;
                dessinerRectArrondi(rowX, y, rowW, rowH, 7.0f, 0.5f, couleurRow);

                u32 couleurTexteRow = estSelect ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : (paramDisponible[i] ? themeSombre.text_main : C2D_Color32(0x90, 0x90, 0x90, 0xFF));
                C2D_Text txtLabel; C2D_TextParse(&txtLabel, textBuffer, libelles[i]); C2D_TextOptimize(&txtLabel);
                C2D_DrawText(&txtLabel, C2D_AtBaseline, rowX + 12.0f, y + rowH * 0.7f, 0.55f, 0.38f, 0.38f, couleurTexteRow);

                if (valeurs[i] != NULL) {
                    u32 couleurValeur = estSelect ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : (paramDisponible[i] ? couleurTexteRow : C2D_Color32(0xC0, 0x40, 0x40, 0xFF));
                    C2D_Text txtVal; C2D_TextParse(&txtVal, textBuffer, valeurs[i]); C2D_TextOptimize(&txtVal);
                    C2D_DrawText(&txtVal, C2D_AtBaseline, rowX + rowW - 130.0f, y + rowH * 0.7f, 0.55f, 0.38f, 0.38f, couleurValeur);
                } else {
                    float chevX = rowX + rowW - 16.0f; float chevY = y + rowH / 2.0f;
                    C2D_DrawTriangle(chevX - 3.0f, chevY - 3.5f, couleurTexteRow, chevX + 3.0f, chevY, couleurTexteRow, chevX - 3.0f, chevY + 3.5f, couleurTexteRow, 0.55f);
                }
            }
        } else if (etatCourant == 8) {
            C2D_Text txtTitreApps; C2D_TextParse(&txtTitreApps, textBuffer, isFrench ? "Gestion des applications" : "Application Management"); C2D_TextOptimize(&txtTitreApps);
            C2D_DrawText(&txtTitreApps, C2D_AtBaseline, 22.0f, 35.0f, 0.5f, 0.62f, 0.62f, themeSombre.text_main);

            float rowXApp = 20.0f, rowWApp = 360.0f, rowHApp = 18.0f, rowGapApp = 4.0f, rowYApp = 50.0f;
            int visibleApp = 8;
            for (int i = 0; i < visibleApp && (i + appMgrScroll) < nbJeuxTotal; i++) {
                int idx = i + appMgrScroll;
                float y = rowYApp + i * (rowHApp + rowGapApp);
                bool estSelect = (appManagerCursor == idx);
                u32 couleurRow = estSelect ? couleurFocusAnimee : themeSombre.card_bg;
                dessinerRectArrondi(rowXApp, y, rowWApp, rowHApp, 8.0f, 0.5f, couleurRow);

                const char* nomApp;
                char bufNomAuto[64];
                if (idx == 0) nomApp = isFrench ? "Cartouche de jeu" : "Game Cartridge";
                else if (idx >= NB_JEUX_FIXES) {
                    int k = idx - NB_JEUX_FIXES;
                    copierChaineSure(bufNomAuto, sizeof(bufNomAuto), (k < nbAppsAuto) ? appsAuto[k].nom : "?");
                    nomApp = bufNomAuto;
                } else {
                    nomApp = nomsApplications[idx];
                }

                u32 couleurTexteRow = estSelect ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : themeSombre.text_main;
                C2D_Text txtNomApp2; C2D_TextParse(&txtNomApp2, textBuffer, nomApp); C2D_TextOptimize(&txtNomApp2);
                C2D_DrawText(&txtNomApp2, C2D_AtBaseline, rowXApp + 14.0f, y + rowHApp * 0.68f, 0.50f, 0.38f, 0.38f, couleurTexteRow);

                const char* etatVisible = appVisible[idx] ? (isFrench ? "AFFICHE" : "SHOWN") : (isFrench ? "MASQUE" : "HIDDEN");
                u32 couleurEtat = appVisible[idx] ? C2D_Color32(0x00, 0xC8, 0x53, 0xFF) : C2D_Color32(0xD5, 0x00, 0x00, 0xFF);
                C2D_Text txtEtatVisible; C2D_TextParse(&txtEtatVisible, textBuffer, etatVisible); C2D_TextOptimize(&txtEtatVisible);
                C2D_DrawText(&txtEtatVisible, C2D_AtBaseline, rowXApp + rowWApp - 90.0f, y + rowHApp * 0.68f, 0.50f, 0.38f, 0.38f, estSelect ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : couleurEtat);
            }
        } else if (etatCourant == 15) {
            C2D_Text txtTitreStorage; C2D_TextParse(&txtTitreStorage, textBuffer, isFrench ? "Gestion des donnees" : "Data Management"); C2D_TextOptimize(&txtTitreStorage);
            C2D_DrawText(&txtTitreStorage, C2D_AtBaseline, 22.0f, 26.0f, 0.5f, 0.55f, 0.55f, themeSombre.text_main);

            struct statvfs stats;
            double totalSD = 0, freeSD = 0;
            if (statvfs("sdmc:/", &stats) == 0) {
                totalSD = (double)stats.f_blocks * stats.f_frsize / (1024.0 * 1024.0 * 1024.0);
                freeSD = (double)stats.f_bfree * stats.f_frsize / (1024.0 * 1024.0 * 1024.0);
            }

            char sdInfo[128];
            snprintf(sdInfo, sizeof(sdInfo), isFrench ? "Carte SD :\n%.2f Go libres sur %.2f Go au total." : "SD Card:\n%.2f GB free of %.2f GB total.", freeSD, totalSD);
            C2D_Text txtSD; C2D_TextParse(&txtSD, textBuffer, sdInfo); C2D_TextOptimize(&txtSD);
            C2D_DrawText(&txtSD, C2D_AtBaseline, 22.0f, 80.0f, 0.5f, 0.5f, 0.5f, themeSombre.text_main);

            char sdHint[64]; snprintf(sdHint, sizeof(sdHint), isFrench ? "[B] Retour" : "[B] Back");
            C2D_Text txtSDHint; C2D_TextParse(&txtSDHint, textBuffer, sdHint); C2D_TextOptimize(&txtSDHint);
            C2D_DrawText(&txtSDHint, C2D_AtBaseline, 22.0f, 200.0f, 0.5f, 0.4f, 0.4f, C2D_Color32(0x90, 0x90, 0x90, 0xFF));
        } else if (etatCourant == 7) {
            C2D_Text txtTitreProfil; C2D_TextParse(&txtTitreProfil, textBuffer, isFrench ? "Profil" : "Profile"); C2D_TextOptimize(&txtTitreProfil);
            C2D_DrawText(&txtTitreProfil, C2D_AtBaseline, 22.0f, 26.0f, 0.5f, 0.55f, 0.55f, themeSombre.text_main);

            float avatarX = 85.0f, avatarY = 118.0f, avatarRad = 46.0f;
            if (profilOptionSelect == 1) dessinerCercleParametrique(avatarX, avatarY, avatarRad + 6.0f, couleurFocusAnimee, 0.45f);
            dessinerCercleParametrique(avatarX - 28.0f, avatarY - 32.0f, 11.0f, couleursIcone[iconeCouleurIndex], 0.49f);
            dessinerCercleParametrique(avatarX + 28.0f, avatarY - 32.0f, 11.0f, couleursIcone[iconeCouleurIndex], 0.49f);
            dessinerCercleParametrique(avatarX, avatarY, avatarRad, couleursIcone[iconeCouleurIndex], 0.5f);
            dessinerCercleParametrique(avatarX - 16.0f, avatarY - 6.0f, 6.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.51f);
            dessinerCercleParametrique(avatarX + 16.0f, avatarY - 6.0f, 6.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.51f);

            C2D_Text txtNomAvatar; C2D_TextParse(&txtNomAvatar, textBuffer, pseudoUtilisateur); C2D_TextOptimize(&txtNomAvatar);
            C2D_DrawText(&txtNomAvatar, C2D_AtBaseline | C2D_AlignCenter, avatarX, avatarY + avatarRad + 26.0f, 0.5f, 0.5f, 0.5f, themeSombre.text_main);

            float colX = 175.0f, colW = 205.0f, rowH = 44.0f, rowGap = 12.0f, colY = 40.0f;

            bool selNom = (profilOptionSelect == 0);
            dessinerRectArrondi(colX, colY, colW, rowH, 11.0f, 0.5f, selNom ? couleurFocusAnimee : themeSombre.card_bg);
            C2D_Text txtLabelNom; C2D_TextParse(&txtLabelNom, textBuffer, isFrench ? "Pseudo" : "Username"); C2D_TextOptimize(&txtLabelNom);
            C2D_DrawText(&txtLabelNom, C2D_AtBaseline, colX + 14.0f, colY + 17.0f, 0.55f, 0.34f, 0.34f, selNom ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : C2D_Color32(0x90, 0x90, 0x90, 0xFF));
            C2D_Text txtValNom; C2D_TextParse(&txtValNom, textBuffer, pseudoUtilisateur); C2D_TextOptimize(&txtValNom);
            C2D_DrawText(&txtValNom, C2D_AtBaseline, colX + 14.0f, colY + 35.0f, 0.55f, 0.46f, 0.46f, selNom ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : themeSombre.text_main);
            if (selNom) {
                C2D_Text txtHintA; C2D_TextParse(&txtHintA, textBuffer, isFrench ? "(A) modifier" : "(A) edit"); C2D_TextOptimize(&txtHintA);
                C2D_DrawText(&txtHintA, C2D_AtBaseline, colX + colW - 62.0f, colY + 35.0f, 0.55f, 0.32f, 0.32f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
            }

            float colY2 = colY + rowH + rowGap;
            bool selCouleur = (profilOptionSelect == 1);
            dessinerRectArrondi(colX, colY2, colW, rowH, 11.0f, 0.5f, selCouleur ? couleurFocusAnimee : themeSombre.card_bg);
            C2D_Text txtLabelCouleur; C2D_TextParse(&txtLabelCouleur, textBuffer, isFrench ? "Couleur de l'avatar" : "Avatar color"); C2D_TextOptimize(&txtLabelCouleur);
            C2D_DrawText(&txtLabelCouleur, C2D_AtBaseline, colX + 14.0f, colY2 + 17.0f, 0.55f, 0.34f, 0.34f, selCouleur ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : C2D_Color32(0x90, 0x90, 0x90, 0xFF));
            for (int c = 0; c < 3; c++) {
                float px = colX + 22.0f + c * 28.0f, py = colY2 + 32.0f;
                if (c == iconeCouleurIndex) dessinerCercleParametrique(px, py, 10.5f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), 0.51f);
                dessinerCercleParametrique(px, py, 7.5f, couleursIcone[c], 0.52f);
            }

            char hintProfil[160]; snprintf(hintProfil, sizeof(hintProfil), isFrench ? "Haut/Bas : changer de reglage    Gauche/Droite : couleur    (A) : modifier le pseudo" : "Up/Down: change setting    Left/Right: color    (A): edit username");
            C2D_Text txtHintProfil; C2D_TextParse(&txtHintProfil, textBuffer, hintProfil); C2D_TextOptimize(&txtHintProfil);
            C2D_DrawText(&txtHintProfil, C2D_AtBaseline, 22.0f, 222.0f, 0.5f, 0.32f, 0.32f, C2D_Color32(0x90, 0x90, 0x90, 0xFF));
        } else if (etatCourant == 11) {
            if (fbiMode == 0) {
                C2D_Text txtTitreFbi; C2D_TextParse(&txtTitreFbi, textBuffer, isFrench ? "Gestionnaire de fichiers" : "File Manager"); C2D_TextOptimize(&txtTitreFbi);
                C2D_DrawText(&txtTitreFbi, C2D_AtBaseline, 22.0f, 26.0f, 0.5f, 0.55f, 0.55f, themeSombre.text_main);

                const char* entreesFr[5] = { "Carte SD (sdmc:/)", "NAND (ctrNand:/)", "TWL (twlNand:/)", "Dumps RomFS", "Titres / Tickets systeme" };
                const char* entreesEn[5] = { "SD Card (sdmc:/)", "NAND (ctrNand:/)", "TWL (twlNand:/)", "RomFS Dumps", "System Titles / Tickets" };
                const char** entreesFbi = isFrench ? entreesFr : entreesEn;
                bool fbiDisponible[5] = { true, false, false, false, false };

                float rowXF = 20.0f, rowWF = 360.0f, rowHF = 26.0f, rowGapF = 6.0f, rowYF = 40.0f;
                for (int i = 0; i < 5; i++) {
                    float y = rowYF + i * (rowHF + rowGapF);
                    bool estSel = (fbiCursor == i);
                    dessinerRectArrondi(rowXF, y, rowWF, rowHF, 9.0f, 0.5f, estSel ? couleurFocusAnimee : themeSombre.card_bg);
                    u32 couleurTxt = estSel ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : (fbiDisponible[i] ? themeSombre.text_main : C2D_Color32(0x90, 0x90, 0x90, 0xFF));
                    C2D_Text txtEntreeFbi; C2D_TextParse(&txtEntreeFbi, textBuffer, entreesFbi[i]); C2D_TextOptimize(&txtEntreeFbi);
                    C2D_DrawText(&txtEntreeFbi, C2D_AtBaseline, rowXF + 14.0f, y + rowHF * 0.66f, 0.55f, 0.42f, 0.42f, couleurTxt);
                }
                if (fbiAccesRefuse) {
                    C2D_Text txtRefus; C2D_TextParse(&txtRefus, textBuffer, isFrench ? "Acces refuse : necessite des permissions systeme supplementaires." : "Access denied: requires additional system permissions."); C2D_TextOptimize(&txtRefus);
                    C2D_DrawText(&txtRefus, C2D_AtBaseline, 20.0f, 212.0f, 0.5f, 0.36f, 0.36f, C2D_Color32(0xD5, 0x00, 0x00, 0xFF));
                }
            } else {
                char cheminAffiche[80];
                int lenChemin = (int)strlen(fbiCheminActuel);
                if (lenChemin > 46) snprintf(cheminAffiche, sizeof(cheminAffiche), "...%s", fbiCheminActuel + (lenChemin - 43));
                else snprintf(cheminAffiche, sizeof(cheminAffiche), "%s", fbiCheminActuel);
                C2D_Text txtChemin; C2D_TextParse(&txtChemin, textBuffer, cheminAffiche); C2D_TextOptimize(&txtChemin);
                C2D_DrawText(&txtChemin, C2D_AtBaseline, 20.0f, 22.0f, 0.5f, 0.42f, 0.42f, themeSombre.text_main);

                if (fbiNbEntrees == 0) {
                    C2D_Text txtVide; C2D_TextParse(&txtVide, textBuffer, isFrench ? "(dossier vide)" : "(empty folder)"); C2D_TextOptimize(&txtVide);
                    C2D_DrawText(&txtVide, C2D_AtBaseline, 20.0f, 50.0f, 0.5f, 0.4f, 0.4f, C2D_Color32(0x90, 0x90, 0x90, 0xFF));
                }

                float rowXL = 20.0f, rowWL = 360.0f, rowHL = 20.0f, rowGapL = 2.0f, rowYL = 34.0f;
                int visible = 8;
                for (int i = 0; i < visible && (i + fbiScrollListe) < fbiNbEntrees; i++) {
                    int idx = i + fbiScrollListe;
                    float y = rowYL + i * (rowHL + rowGapL);
                    bool estSel = (idx == fbiCursorListe);
                    dessinerRectArrondi(rowXL, y, rowWL, rowHL, 7.0f, 0.5f, estSel ? couleurFocusAnimee : themeSombre.card_bg);
                    char ligne[112]; snprintf(ligne, sizeof(ligne), "%s%s", fbiEntreeDossier[idx] ? "[DIR] " : "", fbiEntreeNoms[idx]);
                    C2D_Text txtLigneFbi; C2D_TextParse(&txtLigneFbi, textBuffer, ligne); C2D_TextOptimize(&txtLigneFbi);
                    C2D_DrawText(&txtLigneFbi, C2D_AtBaseline, rowXL + 10.0f, y + rowHL * 0.7f, 0.55f, 0.34f, 0.34f, estSel ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : themeSombre.text_main);
                }
            }
        } else if (etatCourant == 12) {
            if (photoPleinEcran) {
                C2D_DrawRectSolid(0.0f, 0.0f, 0.4f, 400.0f, 240.0f, couleursCielDemo[photoCursor]);
                dessinerIconePaysage(0.0f, 0.0f, 400.0f, 240.0f, couleurMontagneDemo);
            } else {
                float previewX = 20.0f, previewY = 14.0f, previewW = 360.0f, previewH = 175.0f;
                dessinerRectArrondi(previewX, previewY, previewW, previewH, 14.0f, 0.4f, couleursCielDemo[photoCursor]);
                dessinerIconePaysage(previewX, previewY, previewW, previewH, couleurMontagneDemo);

                char legende[64]; snprintf(legende, sizeof(legende), "IMG_%04d.JPG", photoCursor + 1);
                C2D_Text txtLegende; C2D_TextParse(&txtLegende, textBuffer, legende); C2D_TextOptimize(&txtLegende);
                C2D_DrawText(&txtLegende, C2D_AtBaseline, previewX + 12.0f, previewY + previewH + 18.0f, 0.5f, 0.42f, 0.42f, themeSombre.text_main);

                char infosPhoto[64]; snprintf(infosPhoto, sizeof(infosPhoto), isFrench ? "1600 x 1200  -  Aujourd'hui" : "1600 x 1200  -  Today");
                C2D_Text txtInfosPhoto; C2D_TextParse(&txtInfosPhoto, textBuffer, infosPhoto); C2D_TextOptimize(&txtInfosPhoto);
                C2D_DrawText(&txtInfosPhoto, C2D_AtBaseline, previewX + 12.0f, previewY + previewH + 34.0f, 0.5f, 0.34f, 0.34f, C2D_Color32(0x90, 0x90, 0x90, 0xFF));

                char hintZoom[64]; snprintf(hintZoom, sizeof(hintZoom), isFrench ? "(A) Plein ecran" : "(A) Fullscreen");
                C2D_Text txtHintZoom; C2D_TextParse(&txtHintZoom, textBuffer, hintZoom); C2D_TextOptimize(&txtHintZoom);
                C2D_DrawText(&txtHintZoom, C2D_AtBaseline, previewX + previewW - 90.0f, previewY + previewH + 18.0f, 0.5f, 0.34f, 0.34f, C2D_Color32(0x90, 0x90, 0x90, 0xFF));
            }
        } else if (etatCourant == 6) {
            C2D_Text txtTitrePower; C2D_TextParse(&txtTitrePower, textBuffer, isFrench ? "Alimentation" : "Power"); C2D_TextOptimize(&txtTitrePower);
            C2D_DrawText(&txtTitrePower, C2D_AtBaseline, 22.0f, 30.0f, 0.5f, 0.6f, 0.6f, themeSombre.text_main);

            const char* optionsFr[3] = { "Mettre en veille", "Redemarrer l'application", "Eteindre" };
            const char* optionsEn[3] = { "Sleep", "Restart application", "Power off" };
            const char** optionsPower = isFrench ? optionsFr : optionsEn;

            float rowXP = 60.0f, rowWP = 280.0f, rowHP = 34.0f, rowGapP = 12.0f, rowYP = 60.0f;
            for (int i = 0; i < 3; i++) {
                float y = rowYP + i * (rowHP + rowGapP);
                bool estSel = (powerCursor == i);
                dessinerRectArrondi(rowXP, y, rowWP, rowHP, 12.0f, 0.5f, estSel ? couleurFocusAnimee : themeSombre.card_bg);
                C2D_Text txtOptPower; C2D_TextParse(&txtOptPower, textBuffer, optionsPower[i]); C2D_TextOptimize(&txtOptPower);
                C2D_DrawText(&txtOptPower, C2D_AtBaseline | C2D_AlignCenter, rowXP + rowWP / 2.0f, y + rowHP * 0.64f, 0.55f, 0.42f, 0.42f, estSel ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : themeSombre.text_main);
            }
        } else if (etatCourant == 14) {
            C2D_Text txtHeureVeille; C2D_TextParse(&txtHeureVeille, textBuffer, chaineHeure); C2D_TextOptimize(&txtHeureVeille);
            C2D_DrawText(&txtHeureVeille, C2D_AtBaseline | C2D_AlignCenter, 200.0f, 120.0f, 0.5f, 1.0f, 1.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
            char hintVeille[64]; snprintf(hintVeille, sizeof(hintVeille), isFrench ? "Appuyez sur une touche pour reveiller" : "Press any key to wake up");
            C2D_Text txtHintVeille; C2D_TextParse(&txtHintVeille, textBuffer, hintVeille); C2D_TextOptimize(&txtHintVeille);
            C2D_DrawText(&txtHintVeille, C2D_AtBaseline | C2D_AlignCenter, 200.0f, 160.0f, 0.5f, 0.34f, 0.34f, C2D_Color32(0x70, 0x70, 0x70, 0xFF));
        } else {
            char menuBuffer[512]; u32 couleurTexteFinal = themeSombre.text_main;
            if (etatCourant == 4) { snprintf(menuBuffer, sizeof(menuBuffer), "error : serveur introuvable"); }
            else if (etatCourant == 100) {
                couleurTexteFinal = C2D_Color32(0x00, 0xFF, 0x66, 0xFF);
                snprintf(menuBuffer, sizeof(menuBuffer), "Rosalina v3.0 - Secret Developer Menu\n-------------------------------------------------\n %c Debugger Options :      [ Enabled ]\n %c Process List Manager : [ Active ]\n %c Take Screen Capture :  [ Ready ]\n %c Force System Reboot\n-------------------------------------------------\n WARNING: Developer privileges granted.", rosalinaCursor == 0 ? '>' : ' ', rosalinaCursor == 1 ? '>' : ' ', rosalinaCursor == 2 ? '>' : ' ', rosalinaCursor == 3 ? '>' : ' ');
            } else { snprintf(menuBuffer, sizeof(menuBuffer), "..."); }
            C2D_Text txtAppMenu; C2D_TextParse(&txtAppMenu, textBuffer, menuBuffer); C2D_TextOptimize(&txtAppMenu); C2D_DrawText(&txtAppMenu, C2D_AtBaseline, 20.0f, 60.0f, 0.5f, 0.55f, 0.55f, couleurTexteFinal);
        }

        C2D_SceneBegin(bottom);
        if (etatCourant == 14) C2D_TargetClear(bottom, C2D_Color32(0x00, 0x00, 0x00, 0xFF));
        else if (etatCourant == 17) C2D_TargetClear(bottom, C2D_Color32(0x0F, 0x0F, 0x0F, 0xFF));
        else C2D_TargetClear(bottom, themeSombre.bg_bottom);
        C2D_ViewReset();
        if (enConfigInitiale) {
            char instrSetup[96]; snprintf(instrSetup, sizeof(instrSetup), isFrench ? "Veuillez suivre les instructions du setup de configuration" : "Please follow the setup configuration instructions");
            C2D_Text txtInstrSetup; C2D_TextParse(&txtInstrSetup, textBuffer, instrSetup); C2D_TextOptimize(&txtInstrSetup);
            C2D_DrawText(&txtInstrSetup, C2D_AtBaseline | C2D_AlignCenter, 200.0f, 120.0f, 0.5f, 0.36f, 0.36f, themeSombre.text_main);
        } else if (etatCourant == 0) {
            float dockPadX = 14.0f, dockPadY = 10.0f;
            float dockLargeur = (NB_RONDS_BAS * sizeBottom) + ((NB_RONDS_BAS - 1) * spacingBottom) + dockPadX * 2.0f;
            float dockHauteur = sizeBottom + dockPadY * 2.0f;
            dessinerRectArrondi(startXBottom - dockPadX, 100.0f - dockPadY, dockLargeur, dockHauteur, dockHauteur / 2.0f, 0.3f, themeSombre.card_bg);

            for (int i = 0; i < NB_RONDS_BAS; i++) {
                bool estFocusBas = (i == optionBasSelectionnee && mode == FOCUS_BAS);

                float tailleCibleBas = estFocusBas ? sizeBottom * 1.25f : sizeBottom;
                tailleAnimBas[i] += (tailleCibleBas - tailleAnimBas[i]) * 0.2f;
                float tailleAff = tailleAnimBas[i];

                float centerX = startXBottom + (i * (sizeBottom + spacingBottom)) + (sizeBottom / 2.0f);
                float centerY = 100.0f + (sizeBottom / 2.0f) - (estFocusBas ? 4.0f : 0.0f);
                float radius = tailleAff / 2.0f;

                if (estFocusBas) dessinerCercleParametrique(centerX, centerY, radius + 4.0f, couleurFocusAnimee, 0.45f);
                dessinerCercleParametrique(centerX, centerY, radius, themeSombre.rond_gris, 0.5f);
                if (imgLoaded[i]) {
                    C2D_Image img = C2D_SpriteSheetGetImage(spriteSheets[i], 0); float tailleIcone = tailleAff * 0.6f; float scaleX = tailleIcone / img.subtex->width; float scaleY = tailleIcone / img.subtex->height; float offsetX = (tailleAff - tailleIcone) / 2.0f; float offsetY = (tailleAff - tailleIcone) / 2.0f;
                    C2D_DrawImageAt(img, (centerX - radius) + offsetX, (centerY - radius) + offsetY, 0.6f, NULL, scaleX, scaleY);
                }
            }
        } else if (etatCourant == 12) {
            if (photoPleinEcran) {
                char hintFS[64]; snprintf(hintFS, sizeof(hintFS), isFrench ? "(B) Quitter le plein ecran" : "(B) Exit fullscreen");
                C2D_Text txtHintFS; C2D_TextParse(&txtHintFS, textBuffer, hintFS); C2D_TextOptimize(&txtHintFS);
                C2D_DrawText(&txtHintFS, C2D_AtBaseline, 40.0f, 120.0f, 0.5f, 0.5f, 0.5f, themeSombre.text_main);
            } else {
                for (int i = 0; i < NB_PHOTOS_DEMO; i++) {
                    int col = i % 3, row = i / 3;
                    float cx = photoGridX + col * (photoCellSize + photoCellGap);
                    float cy = photoGridY + row * (photoCellSize + photoCellGap);
                    bool sel = (i == photoCursor);
                    if (sel) dessinerRectArrondi(cx - 4.0f, cy - 4.0f, photoCellSize + 8.0f, photoCellSize + 8.0f, 14.0f, 0.45f, couleurFocusAnimee);
                    dessinerRectArrondi(cx, cy, photoCellSize, photoCellSize, 10.0f, 0.5f, couleursCielDemo[i]);
                    dessinerIconePaysage(cx, cy, photoCellSize, photoCellSize, couleurMontagneDemo);
                }
            }
        } else if (etatCourant == 9) {
            char bottomBuffer[160];
            if (navPage == 0) snprintf(bottomBuffer, sizeof(bottomBuffer), isFrench ? "[ Navigateur reel - requetes HTTP ]\n\n[SELECT] Fermer le navigateur" : "[ Real browser - HTTP requests ]\n\n[SELECT] Close browser");
            else snprintf(bottomBuffer, sizeof(bottomBuffer), isFrench ? "[UP/DOWN] Faire defiler\n[A] Nouvelle adresse  |  [SELECT] Retour" : "[UP/DOWN] Scroll\n[A] New address  |  [SELECT] Back");
            C2D_Text txtNav; C2D_TextParse(&txtNav, textBuffer, bottomBuffer); C2D_TextOptimize(&txtNav); C2D_DrawText(&txtNav, C2D_AtBaseline, 20.0f, 100.0f, 0.5f, 0.5f, 0.5f, themeSombre.text_main);
        } else if (etatCourant == 17) {
            // ===================== YOUTUBE (ecran du bas) =====================
            // Rappel des raccourcis : uniquement la saisie d'URL est possible,
            // pas de recherche ni de navigation dans un catalogue.
            float bordXb = 6.0f, bordYb = 6.0f, bordWb = 400.0f - 12.0f, bordHb = 240.0f - 12.0f, bordRb = 16.0f, epaisBb = 4.0f;
            dessinerContourArrondi(bordXb, bordYb, bordWb, bordHb, bordRb, epaisBb, 0.20f, couleurAccentYt, C2D_Color32(0x0A, 0x0A, 0x0A, 0xFF));

            float baseX = bordXb + epaisBb + 10.0f, baseY = bordYb + epaisBb + 16.0f;

            char titreRaccourcis[64]; snprintf(titreRaccourcis, sizeof(titreRaccourcis), isFrench ? "Raccourcis" : "Shortcuts");
            C2D_Text txtTitreRaccourcis; C2D_TextParse(&txtTitreRaccourcis, textBuffer, titreRaccourcis); C2D_TextOptimize(&txtTitreRaccourcis);
            C2D_DrawText(&txtTitreRaccourcis, C2D_AtBaseline, baseX, baseY, 0.5f, 0.36f, 0.36f, couleurAccentYt);

            const char* raccourcisFr[5] = { "[A] Saisir une URL de video", "[Y] Charger YTB (bitview.net)", "[X] Rejouer la derniere URL", "[B] Arreter la lecture en cours", "[SELECT] Quitter Youtube" };
            const char* raccourcisEn[5] = { "[A] Enter a video URL", "[Y] Load YTB (bitview.net)", "[X] Replay last URL", "[B] Stop current playback", "[SELECT] Exit Youtube" };
            const char** raccourcis = isFrench ? raccourcisFr : raccourcisEn;

            float ligneY = baseY + 20.0f;
            for (int i = 0; i < 5; i++) {
                dessinerCercleParametrique(baseX + 3.0f, ligneY - 3.5f, 2.5f, couleurAccentYt, 0.51f);
                C2D_Text txtRac; C2D_TextParse(&txtRac, textBuffer, raccourcis[i]); C2D_TextOptimize(&txtRac);
                C2D_DrawText(&txtRac, C2D_AtBaseline, baseX + 12.0f, ligneY, 0.5f, 0.34f, 0.34f, C2D_Color32(0xEA, 0xEA, 0xEA, 0xFF));
                ligneY += 17.0f;
            }

            if (ytHistoriqueNb > 0) {
                char histLabel[80]; snprintf(histLabel, sizeof(histLabel), isFrench ? "Derniere URL : %s" : "Last URL: %s", ytLibelleUrl(ytHistorique[ytHistoriqueNb - 1]));
                C2D_Text txtHistLabel; C2D_TextParse(&txtHistLabel, textBuffer, histLabel); C2D_TextOptimize(&txtHistLabel);
                C2D_DrawText(&txtHistLabel, C2D_AtBaseline, baseX, ligneY + 8.0f, 0.5f, 0.32f, 0.32f, C2D_Color32(0x90, 0x90, 0x90, 0xFF));
            }
        } else if (etatCourant == 11) {
            char bottomBufferFbi[160];
            if (fbiMode == 0) snprintf(bottomBufferFbi, sizeof(bottomBufferFbi), isFrench ? "[A] Ouvrir  |  [SELECT] Quitter FBI" : "[A] Open  |  [SELECT] Exit FBI");
            else snprintf(bottomBufferFbi, sizeof(bottomBufferFbi), isFrench ? "[A] Ouvrir  |  [B] Dossier parent\n[SELECT] Quitter FBI" : "[A] Open  |  [B] Parent folder\n[SELECT] Exit FBI");
            C2D_Text txtFbiHint; C2D_TextParse(&txtFbiHint, textBuffer, bottomBufferFbi); C2D_TextOptimize(&txtFbiHint); C2D_DrawText(&txtFbiHint, C2D_AtBaseline, 20.0f, 100.0f, 0.5f, 0.5f, 0.5f, themeSombre.text_main);
        } else if (etatCourant == 8) {
            char bottomBuffer2[160]; snprintf(bottomBuffer2, sizeof(bottomBuffer2), isFrench ? "[GAUCHE/DROITE ou A] Afficher/Masquer\n\n[SELECT] Retour aux parametres" : "[LEFT/RIGHT or A] Show/Hide\n\n[SELECT] Back to settings");
            C2D_Text txtAppMgrHint; C2D_TextParse(&txtAppMgrHint, textBuffer, bottomBuffer2); C2D_TextOptimize(&txtAppMgrHint); C2D_DrawText(&txtAppMgrHint, C2D_AtBaseline, 20.0f, 100.0f, 0.5f, 0.5f, 0.5f, themeSombre.text_main);
        } else if (etatCourant == 6) {
            char bottomBufferPower[80]; snprintf(bottomBufferPower, sizeof(bottomBufferPower), isFrench ? "[HAUT/BAS] Naviguer   [A] Valider\n[SELECT] Annuler" : "[UP/DOWN] Navigate   [A] Confirm\n[SELECT] Cancel");
            C2D_Text txtPowerHint; C2D_TextParse(&txtPowerHint, textBuffer, bottomBufferPower); C2D_TextOptimize(&txtPowerHint); C2D_DrawText(&txtPowerHint, C2D_AtBaseline, 30.0f, 110.0f, 0.5f, 0.5f, 0.5f, themeSombre.text_main);
        } else if (etatCourant == 14) {
            // Ecran du bas volontairement vide et noir pendant la veille.
        } else {
            C2D_Text txtQuitter; char bottomBuffer[64]; snprintf(bottomBuffer, sizeof(bottomBuffer), isFrench ? "Appuyez sur SELECT pour quitter" : "Press SELECT to exit");
            C2D_TextParse(&txtQuitter, textBuffer, bottomBuffer); C2D_TextOptimize(&txtQuitter); C2D_DrawText(&txtQuitter, C2D_AtBaseline, 40.0f, 120.0f, 0.5f, 0.6f, 0.6f, themeSombre.text_main);
        }
        C3D_FrameEnd(0);
    }

    for(int i = 0; i < NB_RONDS_BAS; i++) { if(imgLoaded[i]) C2D_SpriteSheetFree(spriteSheets[i]); }
    if (browserImgLoaded) C2D_SpriteSheetFree(browserSheet);
    if (fbiImgLoaded) C2D_SpriteSheetFree(fbiSheet);
    if (hbImgLoaded) C2D_SpriteSheetFree(hbSheet);
    if (ytImgLoaded) C2D_SpriteSheetFree(ytSheet);
    if (checkImgLoaded) C2D_SpriteSheetFree(checkSheet);
    if (cartIconeChargee) C3D_TexDelete(&cartIconeTex);

    for (int i = 0; i < nbAppsAuto; i++) {
        if (appsAuto[i].iconeChargee) C3D_TexDelete(&appsAuto[i].iconeTex);
    }

    C2D_TextBufDelete(textBuffer); C2D_Fini(); C3D_Fini(); amExit(); httpcExit(); romfsExit(); cfguExit(); acExit(); ptmuExit(); gfxExit();
    return 0;
}