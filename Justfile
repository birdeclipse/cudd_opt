configure:
    cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo

build:
    cmake --build build -j{{num_cpus()}}

test: build
    ctest --test-dir build --output-on-failure
