<!-- categoria: Juegos y aplicaciones; orden: 32; titulo: Lince -->
# Lince: your GitHub repositories

**Lince** (`/apps/bin/lince`, in **Start > Internet**) shows the state of your GitHub repositories at a glance: a **tray icon** with the CI traffic light (green: passing; amber: running; red: failing) and the number of open issues and PRs, a desktop **widget**, and a **window** with, per repository, issues, PRs, CI runs (Actions), releases, recent commits and the activity map.

**It is optional and disabled by default.** Enable it in **Settings > Desktop > Lince**, where another checkbox decides whether it starts with the session. While disabled it does not start, does not use the network and does not appear in the tray or on the desktop.

    lince --habilitar | --deshabilitar    same as the Settings checkbox
    lince --ventana                       opens the window (Settings: token, repositories, copies folder, widget)
    lince --refrescar                     refresh now; lince --estado shows what is stored
    lince --repos añadir torvalds/linux   pins a repository (quitar unpins it)
    echo TOKEN | lince --token            stores the token in the keyring

## Account and network

It uses the GitHub REST API over HTTPS (with certificate verification). The **token** is personal and **read-only**; it is stored encrypted in the keyring (`dav llavero abrir` if it is closed), never in clear text. Without a token it works with the low API limit for public repositories. It respects the API quota and shows how much is left. The last data seen is kept in a cache (SQLite), so it opens instantly and offline.

## Local copies

If you have the repository in the copies folder (by default `/home/proyectos/NAME`) its branch and the number of changed files are shown (with SaguiOS's `git`). **Local copy** opens it in Files or, if missing, clones it.
