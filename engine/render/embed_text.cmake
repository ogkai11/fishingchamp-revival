# Turns a text file into a C++ include that defines `static const char NAME[]`.
#   cmake -D IN=<file> -D OUT=<file.inc> -D NAME=<identifier> -P embed_text.cmake
# The text is split into raw-string pieces of at most 4000 characters (MSVC limits a single
# string literal piece to 16 KB).
file(READ "${IN}" content)
string(LENGTH "${content}" len)
set(out "// Generated from ${IN} by embed_text.cmake. Do not edit.\nstatic const char ${NAME}[] =\n")
set(pos 0)
while(pos LESS len)
  math(EXPR remain "${len} - ${pos}")
  if(remain GREATER 4000)
    set(remain 4000)
  endif()
  string(SUBSTRING "${content}" ${pos} ${remain} piece)
  string(APPEND out "R\"FCEMBED(${piece})FCEMBED\"\n")
  math(EXPR pos "${pos} + ${remain}")
endwhile()
string(APPEND out ";\n")
file(WRITE "${OUT}.tmp" "${out}")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.tmp")
