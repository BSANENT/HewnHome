add_library(hewn_core STATIC
  geometry.h geometry.cpp
  curvedwalls.h curvedwalls.cpp
  units.h units.cpp
  model.h model.cpp
  snapping.h snapping.cpp
  serialization.h serialization.cpp
  editing.h editing.cpp
  selection.h selection.cpp
  mesh.h mesh.cpp
  drafting.h drafting.cpp
  planassist.h planassist.cpp
  library.h library.cpp
  stairs.h stairs.cpp
  roof.h roof.cpp
  skeleton.h skeleton.cpp
  trussorder.h trussorder.cpp
  gutters.cpp
  bonusroom.h bonusroom.cpp
  details.h details.cpp detailcatalog.inc
  wallsections.h wallsections.cpp
  materials.h materials.cpp
  fixtures.h fixtures.cpp
  cabinets.h cabinets.cpp
  annotations.h annotations.cpp
  decks.h decks.cpp
  deckplan.h deckplan.cpp
  beams.h beams.cpp
  finishes.h finishes.cpp
  catalog.h catalog.cpp
  schedule.h schedule.cpp
  planset.h planset.cpp
  layout.h layout.cpp
  layersets.h layersets.cpp
  ceiling.h ceiling.cpp
  storypole.h storypole.cpp
  refpoints.h refpoints.cpp
  plandims.h plandims.cpp
  porch.h porch.cpp
  templates.h templates.cpp
  newproject.h newproject.cpp
  costs.h costs.cpp
  foundation.h foundation.cpp
  projectinfo.h projectinfo.cpp
  survey.h survey.cpp
  grading.h grading.cpp
  terrain.h terrain.cpp
  landscape.h landscape.cpp
  presentation.h presentation.cpp
  electrical.h electrical.cpp
  wizard.h wizard.cpp
  framing.h framing.cpp
  mep.h mep.cpp
  presets.h presets.cpp
  trace.h trace.cpp
  site.h site.cpp
  section.h section.cpp
  interior.h interior.cpp
  dxf.h dxf.cpp
  walk.h walk.cpp
  remodel.h remodel.cpp
  polebarn.h polebarn.cpp
  polebarnmesh.h polebarnmesh.cpp
  validate.h validate.cpp
  contractdata.h contractdata.cpp
  energy.h energy.cpp
  bid.h bid.cpp
  changeorder.h changeorder.cpp
  jobfolder.h jobfolder.cpp
  studpacks.h studpacks.cpp
  phases.h phases.cpp
  pricesheet.h pricesheet.cpp
)
target_include_directories(hewn_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# The core only uses QtCore (JSON, strings). No widgets, no GUI.
# zlib reads Excel workbooks (zip archives) for supplier price sheets.
find_package(ZLIB REQUIRED)
target_link_libraries(hewn_core PUBLIC Qt6::Core PRIVATE ZLIB::ZLIB)
