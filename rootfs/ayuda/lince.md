<!-- categoria: Juegos y aplicaciones; orden: 32; titulo: Lince -->
# Lince: tus repositorios de GitHub

**Lince** (`/apps/bin/lince`, en **Inicio > Internet**) muestra de un vistazo el estado de tus repositorios de GitHub: un **icono en la bandeja** con el semáforo del CI (verde: bien; ámbar: en curso; rojo: falla) y el número de issues y PR abiertos, un **widget** en el escritorio y una **ventana** con, por repositorio, issues, PR, ejecuciones de CI (Actions), versiones, commits recientes y el mapa de actividad.

**Es opcional y está deshabilitada de serie.** Se habilita en **Configuración > Escritorio > Lince**, donde otra casilla decide si arranca con la sesión. Deshabilitada no arranca, no usa la red y no sale en la bandeja ni en el escritorio.

    lince --habilitar | --deshabilitar    lo mismo que la casilla de Configuración
    lince --ventana                       abre la ventana (Ajustes: token, repositorios, carpeta de copias, widget)
    lince --refrescar                     un refresco ahora; lince --estado muestra lo guardado
    lince --repos añadir torvalds/linux   fija un repositorio (quitar para soltarlo)
    echo TOKEN | lince --token            guarda el token en el llavero

## Cuenta y red

Usa la API REST de GitHub por HTTPS (con verificación de certificados). El **token** es personal y de **solo lectura**; se guarda cifrado en el llavero (`dav llavero abrir` si está cerrado), nunca en claro. Sin token funciona con el límite bajo de la API para repositorios públicos. Respeta la cuota de la API y muestra cuánta queda. Lo último que vio queda en una caché (SQLite), así que abre al instante y sin red.

## Copias locales

Si tienes el repositorio en la carpeta de copias (por defecto `/home/proyectos/NOMBRE`) se ve su rama y cuántos archivos tienen cambios (con la orden `git` de SaguiOS). **Copia local** la abre en Archivos o, si no existe, la clona.
