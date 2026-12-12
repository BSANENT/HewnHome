qt_add_executable(HewnHome
  main.cpp
  document.h document.cpp
  autosave.h autosave.cpp
  commands.h commands.cpp
  planscene.h planscene.cpp
  planview.h planview.cpp
  pdfexport.h pdfexport.cpp
  materialsdialog.h materialsdialog.cpp
  elevation.h elevation.cpp
  elevationsdialog.h elevationsdialog.cpp
  stepbar.h stepbar.cpp
  propertiespanel.h propertiespanel.cpp
  view3d.h view3d.cpp
  mainwindow.h mainwindow.cpp
)

target_link_libraries(HewnHome PRIVATE hewn_core Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets)

set_target_properties(HewnHome PROPERTIES
  MACOSX_BUNDLE ON
  MACOSX_BUNDLE_GUI_IDENTIFIER "app.hewnhome.HewnHome"
  MACOSX_BUNDLE_BUNDLE_NAME "HewnHome"
  MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
  WIN32_EXECUTABLE ON
)
