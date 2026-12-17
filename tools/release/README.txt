XenoSplat {version}
===================

A Gaussian splat viewer for the Xbox 360. It runs as a homebrew title on a console that runs unsigned code (a
softmodded or JTAG/RGH console with a dashboard such as Aurora), and flies through Scenes: 3D captures made of
thousands of small coloured blobs, called Splats.

https://github.com/boswall/XenoSplat


Installing
----------

Copy the XenoSplat folder from this archive anywhere on the console, by FTP or from a USB stick: for example to
Hdd1:\Games\XenoSplat. Run it from the hard disk if you can; a USB stick works, but loads more slowly.

  XenoSplat/
    default.xex     XenoSplat itself: launch this from your dashboard's file browser
    scenes/         the Scenes folder: XenoSplat lists the Scene files (.xsplat) in here
    tests/          the Check title, which checks XenoSplat draws correctly (tests/README.txt)
    LICENSE.txt, THIRD_PARTY_NOTICES.txt    the licences (Licence, below)

XenoSplat writes settings.txt beside default.xex to remember the Stats overlay's level. Deleting it is always safe.


Using it
--------

XenoSplat opens on the browser, which lists the Scene files in the scenes folder. The highlighted Scene's title,
Splat count and licence show under the list.

  Browser       A                       load the highlighted Scene
                B                       back to the Scene you were flying, if one is loaded
                Back                    quit
                D-pad, left stick       move one entry
                Shoulder buttons        move one page
  Flying        Left stick              move forward, back and sideways
                Right stick             look around
                Left, right trigger     move down, up
                Left stick click        fast movement on or off
                Start                   pause menu
                Back                    Stats overlay: off, frame rate, everything
  Pause menu    A                       Resume, Scene info, Open another scene, Back to the Start camera, Quit
                B, Start                resume
                D-pad, left stick       move one entry
                Shoulder buttons        the first or last entry
  Scene info    B                       back to the pause menu
                D-pad, left stick       scroll a row; shoulder buttons a page

Scene info shows everything the Scene file says about where it came from: title, author, source, licence and the
credit it asks for, and how it was converted.


Your own Scenes
---------------

XenoSplat reads Scene files (.xsplat), which the converter, splatconv, makes on a PC from a trained Gaussian splat:
a .ply file as trainers write, or a .splat file. Scenes from https://superspl.at come with a license.txt beside them.

splatconv needs Python 3.11 or newer. Install it with pip:

  pip install "git+https://github.com/boswall/XenoSplat.git#subdirectory=converter"

or, from a copy of the repository, pip install ./converter. Then convert a Source:

  splatconv convert scene.ply -o my_scene.xsplat --info license.txt

--info reads the title, author, source and licence from superspl.at's license.txt. Without one, give them yourself
with --title, --author, --source, --licence and --attribution. splatconv won't write a Scene file with no licence
unless you add --no-licence. If the Scene comes out upside down or turned, try --up +y, or --rotate x,y,z in degrees;
splatconv convert --help lists every option.

Copy the .xsplat file into the scenes folder, beside the others, and it shows in the browser next time you open it.

How big a Scene can be: BMX Bicycle, about 90,000 Splats, flies at 60 frames a second. Larger Scenes fly more
slowly: a million Splats load in a few seconds and still fly. The largest need more memory than the console has, and
the browser says so when one won't load.


Bundled Scenes
--------------

The Scenes in the scenes folder were converted from these Sources. Each Scene file carries the same credit in its
Scene info, which XenoSplat shows from the pause menu.

{credits}

Converted for the Xbox 360 by splatconv: view-dependent colour removed, quantised to 16 bytes a Splat.


Licence
-------

XenoSplat is under the MIT licence: LICENSE.txt. The Scenes aren't covered by it; each keeps its author's licence,
given above and in its Scene info. XenoSplat is built with xsdk, whose licence and third-party notices are in
THIRD_PARTY_NOTICES.txt.
