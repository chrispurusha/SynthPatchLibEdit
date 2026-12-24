# What the Windows and Linux builds take beyond src/ and SynthLib/src/. Sourced by SynthLib's do-windows-app and do-linux-app.
EXTRA_SOURCES=($SL/plugin/synthlibFrontPanel.c)
EXTRA_INCLUDES=(-I$SL/plugin -I$SL/audio)
for dir in $ROOT/../AllAlike/{Nl3Alike,Sn2Alike,VoyAlike,Z1Alike}/src(N); do    # the drawn front panels, where AllAlike is
    EXTRA_INCLUDES+=(-I$dir)
done
