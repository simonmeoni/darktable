# the CSS files of the tools of the app, one after the other in one file
file(GLOB files "${TOOLS}/*/*.css")
list(SORT files)
set(all "/* made from src/gui/app/<tool>/<tool>.css */\n")
foreach(file ${files})
  file(READ "${file}" text)
  string(APPEND all "\n${text}")
endforeach()
file(WRITE "${OUTPUT}" "${all}")
