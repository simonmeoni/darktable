# one directory per tool: a new test_*.c is picked up without editing this file
file(GLOB APP_TESTS CONFIGURE_DEPENDS "test_*.c" "*/test_*.c")

foreach(APP_TEST ${APP_TESTS})
  get_filename_component(APP_TEST_NAME ${APP_TEST} NAME_WE)
  add_cmocka_test(${APP_TEST_NAME}
                  SOURCES ${APP_TEST}
                  LINK_LIBRARIES lib_darktable cmocka)
  # 77 is for tests that find no display
  set_tests_properties(${APP_TEST_NAME} PROPERTIES SKIP_RETURN_CODE 77)
  if(WIN32)
    _copy_required_library(${APP_TEST_NAME} lib_darktable)
  endif(WIN32)
endforeach()
