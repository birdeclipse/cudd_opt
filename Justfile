configure:
    cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo

build:
    cmake --build build -j8

test: build
    ctest --test-dir build --output-on-failure
