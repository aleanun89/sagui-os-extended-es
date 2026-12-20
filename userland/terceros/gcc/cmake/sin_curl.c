/* SPDX-License-Identifier: GPL-3.0-or-later
 * sin_curl.c - el CMake de dentro del SaguiOS va sin libcurl (D648): para descargar está el `curl` del sistema, y la
 * libcurl que trae CMake va sin TLS, así que casi ninguna dirección de hoy le serviría. Esto da a CMake las pocas
 * funciones de la libcurl que llama (cmCurl.cxx y cmFileCommand.cxx, con las cabeceras de la propia libcurl) y
 * TODA transferencia falla, con un mensaje que dice por qué: file(DOWNLOAD) y file(UPLOAD) (y con ellos
 * FetchContent y ExternalProject por URL) devuelven el error a quien los llama, no un fichero vacío.
 */
#include <stdlib.h>
#include <cmcurl/include/curl/curl.h>

#undef curl_easy_setopt

struct asa { int usada; };

CURLcode curl_global_init(long opciones) { (void)opciones; return CURLE_OK; }
void curl_global_cleanup(void) {}

CURL *curl_easy_init(void) { return (CURL *)calloc(1, sizeof(struct asa)); }
void curl_easy_cleanup(CURL *c) { free(c); }

/* Las opciones no importan: lo que cuenta es curl_easy_perform, que siempre falla. */
CURLcode curl_easy_setopt(CURL *c, CURLoption opcion, ...) {
  (void)opcion;
  return c ? CURLE_OK : CURLE_BAD_FUNCTION_ARGUMENT;
}

CURLcode curl_easy_perform(CURL *c) {
  return c ? CURLE_UNSUPPORTED_PROTOCOL : CURLE_BAD_FUNCTION_ARGUMENT;
}

const char *curl_easy_strerror(CURLcode e) {
  switch (e) {
    case CURLE_OK: return "No error";
    case CURLE_UNSUPPORTED_PROTOCOL:
      return "este CMake no lleva curl y no puede descargar ni subir ficheros: hazlo antes con el programa curl";
    default: return "Bad argument";
  }
}

/* CMake lee de aquí si hay TLS (cmake -E capabilities): ningún protocolo, ninguna característica. */
curl_version_info_data *curl_version_info(CURLversion v) {
  static const char *const protocolos[] = { NULL };
  static curl_version_info_data info;
  (void)v;
  info.age = CURLVERSION_FIRST;
  info.version = "ninguna";
  info.host = "SaguiOS";
  info.protocols = protocolos;
  return &info;
}

/* Las cabeceras de una petición: listas de verdad (CMake las construye antes de llamar a perform). */
struct curl_slist *curl_slist_append(struct curl_slist *l, const char *texto) {
  struct curl_slist *n = (struct curl_slist *)malloc(sizeof *n), *f = l;
  size_t t = 0;
  if (n == NULL) return NULL;
  while (texto[t]) t++;
  n->data = (char *)malloc(t + 1);
  if (n->data == NULL) { free(n); return NULL; }
  for (size_t i = 0; i <= t; i++) n->data[i] = texto[i];
  n->next = NULL;
  if (l == NULL) return n;
  while (f->next) f = f->next;
  f->next = n;
  return l;
}

void curl_slist_free_all(struct curl_slist *l) {
  while (l) {
    struct curl_slist *s = l->next;
    free(l->data);
    free(l);
    l = s;
  }
}
