# Everything but main() is a library, so the UI tests can drive the real window.
add_library(hewn_ui STATIC
  document.h document.cpp
  autosave.h autosave.cpp
  commands.h commands.cpp
  planscene.h planscene.cpp
  planview.h planview.cpp planviewdrafting.cpp
  checkerpanel.h checkerpanel.cpp
  hovertips.h hovertips.cpp
  tutorial.h tutorial.cpp
  mainwindow_drafting.cpp
  mainwindow_planassist.cpp
  mainwindow_splitjoin.cpp
  mainwindow_library.cpp
  mainwindow_snap.cpp
  mainwindow_layersets.cpp
  mainwindow_ease.cpp recentprojects.h
  layersetui.h layersetui.cpp
  snappanel.h snappanel.cpp
  layouttab_presets.cpp
  layouttab_sheets.cpp
  planscene_overlays.cpp
  planscene_ceiling.cpp
  planviewassist.cpp
  planviewguides.cpp
  planviewentry.cpp
  planviewsplit.cpp
  planviewbeams.cpp
  planviewcurves.cpp
  planviewsite.cpp
  planviewquick.cpp
  planviewinline.cpp
  planviewfeedback.cpp
  presentationwindow.h presentationwindow.cpp
  pdfexport.h pdfexport.cpp
  materialsdialog.h materialsdialog.cpp
  finishesdialog.h finishesdialog.cpp
  paintpanel.h paintpanel.cpp
  elevation.h elevation.cpp
  elevationsdialog.h elevationsdialog.cpp
  stepbar.h stepbar.cpp
  theme.h theme.cpp
  icons.h icons.cpp
  propertiespanel.h propertiespanel.cpp propertiesmulti.cpp
  view3d.h view3d.cpp
  mainwindow.h mainwindow.cpp
  sketchimport.h sketchimport.cpp
  sectionview.h sectionview.cpp
  detailsdialog.h detailsdialog.cpp
  commandpalette.h commandpalette.cpp
  interiorview.h interiorview.cpp
  wallframingview.h wallframingview.cpp
  plumbingdiagramview.h plumbingdiagramview.cpp
  deckframingview.h deckframingview.cpp
  trussorderdialog.h trussorderdialog.cpp
  takeoffdialogs.h takeoffdialogs.cpp
  dxfexport.h dxfexport.cpp
  plansetdialog.h plansetdialog.cpp
  polebarndraw.h polebarndraw.cpp
  polebarnworkspace.h polebarnworkspace.cpp
  polebarncanvas.cpp polebarnedit.cpp polebarnhelpers.h
  drawingtab.h drawingtab.cpp
  layoutpaint.h layoutpaint.cpp
  pdflinks.h pdflinks.cpp
  sheetstyle.h sheetstyle.cpp
  pdflayers.h pdflayers.cpp
  layouttab.h layouttab.cpp
  plansetlayout.h plansetlayout.cpp
  projectinfodialog.h projectinfodialog.cpp
  sitesurvey.h sitesurvey.cpp
  electricaldialog.h electricaldialog.cpp
  contractordialogs.h contractordialogs.cpp
  wizarddialog.h wizarddialog.cpp
  floorcopydialog.h floorcopydialog.cpp
  trialdialog.h trialdialog.cpp
  newprojectdialog.h newprojectdialog.cpp
)
target_include_directories(hewn_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(hewn_ui PUBLIC hewn_core Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Network)
if(TARGET Qt6::Pdf)
  target_link_libraries(hewn_ui PUBLIC Qt6::Pdf)
  target_compile_definitions(hewn_ui PUBLIC HEWN_HAVE_PDF)
endif()

qt_add_executable(HewnHome main.cpp)

# The app icon is made from packaging/macos/icon-1024.png by make-icns.sh (macOS only).
set(HEWN_ICNS ${PROJECT_SOURCE_DIR}/packaging/macos/HewnHome.icns)
if(APPLE AND EXISTS ${HEWN_ICNS})
  target_sources(HewnHome PRIVATE ${HEWN_ICNS})
  set_source_files_properties(${HEWN_ICNS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()

# Which build this is, shown in the corner of the window: the commit, its date,
# and the CI run number when built by GitHub Actions.
execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
                OUTPUT_VARIABLE HEWN_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
execute_process(COMMAND git log -1 --format=%cs WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
                OUTPUT_VARIABLE HEWN_COMMIT_DATE OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
set(HEWN_RUN "$ENV{GITHUB_RUN_NUMBER}")
target_compile_definitions(hewn_ui PUBLIC HEWN_VERSION="${PROJECT_VERSION}" HEWN_COMMIT="${HEWN_COMMIT}"
                           HEWN_COMMIT_DATE="${HEWN_COMMIT_DATE}" HEWN_RUN="${HEWN_RUN}")

target_link_libraries(HewnHome PRIVATE hewn_ui)

# The normal build never asks for a code. Configure with -DHEWN_TRIAL_BUILD=ON for a separate
# trial version that asks for the trial code ("30dayfree") and stops 30 days after it is entered.
option(HEWN_TRIAL_BUILD "Build the 30-day trial version" OFF)
if(HEWN_TRIAL_BUILD)
  target_compile_definitions(hewn_ui PUBLIC HEWN_TRIAL_BUILD)
endif()

set_target_properties(HewnHome PROPERTIES
  MACOSX_BUNDLE ON
  MACOSX_BUNDLE_INFO_PLIST ${PROJECT_SOURCE_DIR}/packaging/macos/Info.plist.in
  MACOSX_BUNDLE_GUI_IDENTIFIER "app.hewnhome.HewnHome"
  MACOSX_BUNDLE_BUNDLE_NAME "HewnHome"
  MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
  WIN32_EXECUTABLE ON
)
