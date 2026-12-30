arduino_sketch(vnc-server-callback vnc-server-callback/vnc-server-callback.ino
               LIBRARIES TinyVNC DEFINITIONS TINYVNC_AUTO_NAMESPACE)

arduino_sketch(vnc-server-drawing vnc-server-drawing/vnc-server-drawing.ino
               LIBRARIES TinyVNC DEFINITIONS TINYGPU_AUTO_NAMESPACE TINYVNC_AUTO_NAMESPACE)

# The client and TinyMaterialDesign need SDL on the desktop
find_package(SDL2 QUIET)
if(SDL2_FOUND)
  arduino_sketch(vnc-client vnc-client/vnc-client.ino
                 LIBRARIES TinyVNC SDL2::SDL2
                 DEFINITIONS TINYGPU_AUTO_NAMESPACE TINYVNC_AUTO_NAMESPACE)
  foreach(name vnc-server-material-design vnc-server-mirror-display)
    arduino_sketch(${name} ${name}/${name}.ino
                   LIBRARIES TinyVNC TinyMaterialDesign SDL2::SDL2
                   DEFINITIONS TINYGPU_AUTO_NAMESPACE TINYMD_AUTO_NAMESPACE TINYVNC_AUTO_NAMESPACE)
  endforeach()
else()
  message(STATUS "SDL2 not found: only vnc-server-drawing and vnc-server-callback are built")
endif()
# vnc-server-ethernet is for real hardware only
