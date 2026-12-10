# Script mode helper of af_embed_asset(): write INPUT as a C byte array
# named SYMBOL into OUTPUT.
file(READ "${INPUT}" hex HEX)
string(LENGTH "${hex}" hex_length)
math(EXPR size "${hex_length} / 2")
# "89504e47..." -> "0x89,0x50,0x4e,0x47,..."
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE "${OUTPUT}"
  "/* Generated from ${INPUT} by cmake/AfEmbedAsset.cmake; do not edit. */\n"
  "const unsigned char ${SYMBOL}[] = {${bytes}};\n"
  "const unsigned int ${SYMBOL}_size = ${size};\n")
