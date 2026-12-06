# cmake -D IN=<text file> -D OUT=<.inc file> -D NAME=<identifier> -P embed_text.cmake
#
# Writes a C++ fragment that defines `constexpr std::string_view NAME` with the file's text.
# The text is split into raw-string pieces of at most 8000 bytes (MSVC limits one literal piece
# to 16 KB). The file must not contain the delimiter ")FCTXT".
file(READ "${IN}" _text)
string(LENGTH "${_text}" _len)
set(_out "// Generated from ${IN} by cmake/embed_text.cmake. Do not edit.\n")
string(APPEND _out "inline constexpr std::string_view ${NAME} =\n")
set(_pos 0)
if(_len EQUAL 0)
  string(APPEND _out "    \"\"")
endif()
while(_pos LESS _len)
  string(SUBSTRING "${_text}" ${_pos} 8000 _piece)
  string(APPEND _out "    R\"FCTXT(${_piece})FCTXT\"\n")
  math(EXPR _pos "${_pos} + 8000")
endwhile()
string(APPEND _out ";\n")
file(WRITE "${OUT}.tmp" "${_out}")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.tmp")
