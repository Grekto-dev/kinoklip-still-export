# Throwaway Kinoklip profile for the tests: nothing of the real one is read or written.
export T=${T:-$HOME/.hermes/cache/scratch/kstill-test}
M=${M:-$T/module}
kk() { # kk [flatpak options --] kinoklip arguments, in the test profile
    flatpak run --nosocket=wayland $KKFLAGS --command=sh org.kinoklip.Kinoklip -c '
        export XDG_CONFIG_HOME='"$T"'/config XDG_DATA_HOME='"$T"'/data XDG_CACHE_HOME='"$T"'/cache XDG_STATE_HOME='"$T"'/state
        exec kinoklip "$@"' sh "$@"
}
BASE_PLUGIN_PATH=/app/lib/plugins:/usr/share/runtime/lib/plugins # what the KDE runtime sets
with_module() { KKFLAGS="--env=QT_QPA_GENERIC_PLUGINS=kkstillexport --env=QT_PLUGIN_PATH=$BASE_PLUGIN_PATH:$M $KKFLAGS"; }
