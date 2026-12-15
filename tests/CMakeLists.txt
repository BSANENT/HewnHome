qt_add_executable(test_core test_core.cpp)
target_link_libraries(test_core PRIVATE hewn_core Qt6::Test)
add_test(NAME test_core COMMAND test_core)

# The "make the app easier" work: core helpers, and the window driven like a person (needs a display).
qt_add_executable(test_ease test_ease.cpp)
target_link_libraries(test_ease PRIVATE hewn_core Qt6::Test)
add_test(NAME test_ease COMMAND test_ease)
qt_add_executable(test_ease_ui test_ease_ui.cpp)
target_link_libraries(test_ease_ui PRIVATE hewn_ui Qt6::Test)
add_test(NAME test_ease_ui COMMAND test_ease_ui)

qt_add_executable(test_polebarn test_polebarn.cpp)
target_link_libraries(test_polebarn PRIVATE hewn_core Qt6::Test)
add_test(NAME test_polebarn COMMAND test_polebarn)

qt_add_executable(test_drafting test_drafting.cpp)
target_link_libraries(test_drafting PRIVATE hewn_core Qt6::Test)
add_test(NAME test_drafting COMMAND test_drafting)

qt_add_executable(test_planassist test_planassist.cpp)
target_link_libraries(test_planassist PRIVATE hewn_core Qt6::Test)
add_test(NAME test_planassist COMMAND test_planassist)

qt_add_executable(test_splitjoin test_splitjoin.cpp)
target_link_libraries(test_splitjoin PRIVATE hewn_core Qt6::Test)
add_test(NAME test_splitjoin COMMAND test_splitjoin)

qt_add_executable(test_library test_library.cpp)
target_link_libraries(test_library PRIVATE hewn_core Qt6::Test)
add_test(NAME test_library COMMAND test_library)

qt_add_executable(test_curves test_curves.cpp)
target_link_libraries(test_curves PRIVATE hewn_core Qt6::Test)
add_test(NAME test_curves COMMAND test_curves)

qt_add_executable(test_plans test_plans.cpp)
target_link_libraries(test_plans PRIVATE hewn_core Qt6::Test)
add_test(NAME test_plans COMMAND test_plans)

qt_add_executable(test_terrain test_terrain.cpp)
target_link_libraries(test_terrain PRIVATE hewn_core Qt6::Test)
add_test(NAME test_terrain COMMAND test_terrain)

qt_add_executable(test_decks test_decks.cpp)
target_link_libraries(test_decks PRIVATE hewn_core Qt6::Test)
add_test(NAME test_decks COMMAND test_decks)

qt_add_executable(test_beams test_beams.cpp)
target_link_libraries(test_beams PRIVATE hewn_core Qt6::Test)
add_test(NAME test_beams COMMAND test_beams)

# The real main window, driven by mouse and keyboard. Needs a display (xvfb-run on Linux).
qt_add_executable(test_ui test_ui.cpp)
target_link_libraries(test_ui PRIVATE hewn_ui Qt6::Test)
add_test(NAME test_ui COMMAND test_ui)
# macOS CI runners draw with a slow software renderer, so give the whole
# window-driving suite longer there. Every case still runs.
if(APPLE)
    set_tests_properties(test_ui PROPERTIES TIMEOUT 2400)
else()
    set_tests_properties(test_ui PROPERTIES TIMEOUT 900)
endif()

qt_add_executable(test_contractor test_contractor.cpp)
target_link_libraries(test_contractor PRIVATE hewn_core Qt6::Gui Qt6::Test)
add_test(NAME test_contractor COMMAND test_contractor)

qt_add_executable(test_spans test_spans.cpp)
target_link_libraries(test_spans PRIVATE hewn_core Qt6::Test)
add_test(NAME test_spans COMMAND test_spans)

qt_add_executable(test_mep test_mep.cpp)
target_link_libraries(test_mep PRIVATE hewn_core Qt6::Test)
add_test(NAME test_mep COMMAND test_mep)

qt_add_executable(test_interiors test_interiors.cpp)
target_link_libraries(test_interiors PRIVATE hewn_core Qt6::Test)
add_test(NAME test_interiors COMMAND test_interiors)

qt_add_executable(test_takeoff test_takeoff.cpp)
target_link_libraries(test_takeoff PRIVATE hewn_core Qt6::Test)
add_test(NAME test_takeoff COMMAND test_takeoff)

qt_add_executable(test_snaplayers test_snaplayers.cpp)
target_link_libraries(test_snaplayers PRIVATE hewn_core Qt6::Test)
add_test(NAME test_snaplayers COMMAND test_snaplayers)

qt_add_executable(test_sheets test_sheets.cpp)
target_link_libraries(test_sheets PRIVATE hewn_core Qt6::Gui Qt6::Test)
add_test(NAME test_sheets COMMAND test_sheets)

# The 30-day trial: the code, expiry and clock rules.
qt_add_executable(test_trial test_trial.cpp)
target_link_libraries(test_trial PRIVATE hewn_core Qt6::Test)
add_test(NAME test_trial COMMAND test_trial)
