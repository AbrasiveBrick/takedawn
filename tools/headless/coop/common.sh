W=${W:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)}
S=${S:-$W/build/coop-runs/s1}
source $W/tools/headless/scene_lib.sh
source $W/tools/headless/td3_lib.sh
source $W/tools/headless/td4_lib.sh
mkdir -p $S; export REPO=$W BIN=${BIN:-$W/bin/burnout3} SAVES=none RECOMP_PB_BACKEND=vulkan SCENE_TIMEOUT=${SCENE_TIMEOUT:-300}
# fresh save root <name>: copy of the user's save
# SRC_<name>=<an earlier run's root>: start from that copy instead (its career)
fresh_root() {
    local R=$S/root$1 U="$HOME/.local/share/takedawn pal" src
    src=$(eval echo "\${SRC_$1:-}")
    [ -n "$src" ] && U=$src
    rm -rf "$R"; mkdir -p "$R"/{TDATA,TitleData,UserData,SystemData,Cache}
    cp -r "$U/UDATA" "$R/"; cp --sparse=always "$U/Partition0.img" "$U/Partition5.img" "$R/"
    U="$HOME/.local/share/takedawn pal"         # the disc's files: always the installed ones (read only)
    ln -sfn "$U/Game" "$R/Game"; ln -sfn "$U/generated-mods" "$R/generated-mods"
}
# Never the public lobby: TAKEDAWN_ONLINE=lan went to the project's public
# server (vps4954) when no LAN lobby answered. run_pair.sh starts a lobby of
# its own on this machine (build/lobby/takedawn-lobby) at LOBBY_PORT.
LOBBY_PORT=${LOBBY_PORT:-31810}
NET_ENV="TAKEDAWN_ONLINE=1 RECOMP_ONLINE_SERVER=127.0.0.1:$LOBBY_PORT TAKEDAWN_UPNP=0"
