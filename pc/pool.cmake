# Turns an object pool into a C++ file: cmake -DIN=pool.iop -DOUT=pool.cpp -DNAME=DEMO_POOL -P pool.cmake
file(READ "${IN}" hex HEX)
string(LENGTH "${hex}" length)
math(EXPR size "${length} / 2")
string(REGEX REPLACE "(................................)" "\\1\n" hex "${hex}")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," hex "${hex}")
file(WRITE "${OUT}" "extern const unsigned char ${NAME}[];\nextern const unsigned int ${NAME}_SIZE;\nconst unsigned char ${NAME}[] = {\n${hex}\n};\nconst unsigned int ${NAME}_SIZE = ${size};\n")
