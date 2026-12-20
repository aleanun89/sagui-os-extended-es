// SPDX-License-Identifier: GPL-3.0-or-later
/* intl_sagui.cpp - gettext mínimo para Luanti (D675).
 *
 * El catálogo es el .po de Luanti (po/<idioma>/luanti.po, de su Weblate), copiado a /apps/luanti/locale/<idioma>/LC_MESSAGES/
 * y leído entero la primera vez que se traduce algo. Los textos se quedan en UTF-8: Luanti los pasa a anchos y los dibuja con
 * sus letras (FreeType); lo único que sale al sistema es el título de la ventana, y eso lo convierte la SDL.
 *
 * El idioma: LANGUAGE (lo pone Luanti con el ajuste «language»), si no LANG, si no el del sistema (idioma_actual(): «es»,
 * «pt_BR», «en»). Se prueba el nombre entero y luego sin el país (pt_BR -> pt). Plurales: n != 1, la regla de los idiomas que
 * se instalan (español y portugués). Las entradas «fuzzy» (sin revisar) no se usan, como msgfmt. */
#include "libintl.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>

extern "C" const char *idioma_actual(void);
extern "C" void registrar(const char *fmt, ...);

namespace {

struct Catalogo {
    std::mutex m;
    bool lido = false;
    std::string dir, dominio = "messages";
    std::unordered_map<std::string, std::string> um;               // msgid -> msgstr
    std::unordered_map<std::string, std::string> plural;           // msgid -> msgstr[1]
} cat;

std::string desescapar(const char *p)
{
    std::string r;
    const char *a = strchr(p, '"');
    if (!a) return r;
    for (a++; *a && *a != '"'; a++) {
        if (*a != '\\' || !a[1]) { r += *a; continue; }
        a++;
        switch (*a) {
        case 'n': r += '\n'; break;
        case 't': r += '\t'; break;
        case 'r': r += '\r'; break;
        default: r += *a;   // \" \\ y lo demás, tal cual
        }
    }
    return r;
}

bool ler_po(const std::string &f)
{
    FILE *a = fopen(f.c_str(), "r");
    if (!a) return false;
    std::string id, idp, s0, s1, *cur = nullptr;
    bool fuzzy = false, fuzzy_prox = false, tem = false;
    auto guardar = [&]() {
        if (tem && !id.empty() && !fuzzy) {
            if (!s0.empty()) cat.um[id] = s0;
            if (!idp.empty() && !s1.empty()) cat.plural[id] = s1;
        }
        id.clear(); idp.clear(); s0.clear(); s1.clear();
        cur = nullptr;
        tem = false;
    };
    char l[4096];
    while (fgets(l, sizeof l, a)) {
        if (l[0] == '#') {
            if (l[1] == ',' && strstr(l, "fuzzy")) fuzzy_prox = true;
            continue;
        }
        if (!strncmp(l, "msgctxt", 7)) { guardar(); cur = nullptr; continue; }   // Luanti no usa contextos
        if (!strncmp(l, "msgid_plural", 12)) { idp = desescapar(l); cur = &idp; continue; }
        if (!strncmp(l, "msgid", 5)) {
            guardar();
            fuzzy = fuzzy_prox;
            fuzzy_prox = false;
            id = desescapar(l);
            cur = &id;
            tem = true;
            continue;
        }
        if (!strncmp(l, "msgstr[0]", 9)) { s0 = desescapar(l + 9); cur = &s0; continue; }
        if (!strncmp(l, "msgstr[1]", 9)) { s1 = desescapar(l + 9); cur = &s1; continue; }
        if (!strncmp(l, "msgstr[", 7)) { cur = nullptr; continue; }
        if (!strncmp(l, "msgstr", 6)) { s0 = desescapar(l + 6); cur = &s0; continue; }
        if (l[0] == '"' && cur) *cur += desescapar(l);
    }
    guardar();
    fclose(a);
    return true;
}

void carregar()
{
    if (cat.lido || cat.dir.empty()) return;   // antes de bindtextdomain, sin traducir (y se vuelve a mirar después)
    cat.lido = true;
    const char *l = getenv("LANGUAGE");
    if (!l || !*l) l = getenv("LANG");
    if (!l || !*l) l = idioma_actual();
    if (!l || !*l) return;
    std::string lang(l);
    lang = lang.substr(0, lang.find(':'));   // LANGUAGE puede llevar una lista
    lang = lang.substr(0, lang.find('.'));   // es_ES.UTF-8 -> es_ES
    lang = lang.substr(0, lang.find('@'));
    if (lang.empty() || lang == "C" || lang == "en") return;
    std::string base = cat.dir + "/";
    bool ok = ler_po(base + lang + "/LC_MESSAGES/" + cat.dominio + ".po");
    size_t g = lang.find('_');
    if (!ok && g != std::string::npos) ok = ler_po(base + lang.substr(0, g) + "/LC_MESSAGES/" + cat.dominio + ".po");
    registrar("[LUANTI] textos: idioma %s, %u traducciones%s", lang.c_str(), (unsigned)cat.um.size(), ok ? "" : " (sin catalogo)");
}

} // namespace

extern "C" {

char *gettext(const char *id)
{
    if (!id) return nullptr;
    std::lock_guard<std::mutex> g(cat.m);
    carregar();
    auto it = cat.um.find(id);
    return const_cast<char *>(it == cat.um.end() ? id : it->second.c_str());   // el mapa no cambia una vez leído
}

char *dgettext(const char *, const char *id) { return gettext(id); }

char *ngettext(const char *id, const char *idp, unsigned long n)
{
    std::lock_guard<std::mutex> g(cat.m);
    carregar();
    if (n == 1) {
        auto it = cat.um.find(id);
        return const_cast<char *>(it == cat.um.end() ? id : it->second.c_str());
    }
    auto it = cat.plural.find(id);
    return const_cast<char *>(it == cat.plural.end() ? idp : it->second.c_str());
}

char *bindtextdomain(const char *dom, const char *dir)
{
    std::lock_guard<std::mutex> g(cat.m);
    if (dom) cat.dominio = dom;
    if (dir) { cat.dir = dir; cat.lido = false; cat.um.clear(); cat.plural.clear(); }
    return const_cast<char *>(cat.dir.c_str());
}

char *textdomain(const char *dom)
{
    std::lock_guard<std::mutex> g(cat.m);
    if (dom) cat.dominio = dom;
    return const_cast<char *>(cat.dominio.c_str());
}

char *bind_textdomain_codeset(const char *, const char *cs) { return const_cast<char *>(cs ? cs : "UTF-8"); }

} // extern "C"
