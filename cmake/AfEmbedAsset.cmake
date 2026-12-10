# Script mode helper of af_embed_asset(): write INPUT as a byte array with C
# linkage named SYMBOL into the C++ source OUTPUT.
file(READ "${INPUT}" hex HEX)
string(LENGTH "${hex}" hex_length)
math(EXPR size "${hex_length} / 2")
# "89504e47..." -> "0x89,0x50,0x4e,0x47,..."
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE "${OUTPUT}"
  "/* Generated from ${INPUT} by cmake/AfEmbedAsset.cmake; do not edit. */\n"
  "extern \"C\" {\n"
  "extern const unsigned char ${SYMBOL}[] = {${bytes}};\n"
  "extern const unsigned int ${SYMBOL}_size = ${size};\n"
  "}\n")
