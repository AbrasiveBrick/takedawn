W=${W:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)}
S=${S:-$W/build/coop-runs/s1}
source $W/tools/headless/scene_lib.sh
source $W/tools/headless/td3_lib.sh
source $W/tools/headless/td4_lib.sh
mkdir -p $S; export REPO=$W BIN=${BIN:-$W/bin/burnout3} SAVES=none RECOMP_PB_BACKEND=vulkan SCENE_TIMEOUT=${SCENE_TIMEOUT:-300}
# fresh save root <name>: copy of the user's save
fresh_root() {
    local R=$S/root$1 U="$HOME/.local/share/takedawn pal"
    rm -rf "$R"; mkdir -p "$R"/{TDATA,TitleData,UserData,SystemData,Cache}
    cp -r "$U/UDATA" "$R/"; cp --sparse=always "$U/Partition0.img" "$U/Partition5.img" "$R/"
    ln -sfn "$U/Game" "$R/Game"; ln -sfn "$U/generated-mods" "$R/generated-mods"
}
