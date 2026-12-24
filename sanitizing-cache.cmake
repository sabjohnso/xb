# Enable AddressSanitizer and UndefinedBehaviorSanitizer for C++.
# Select Release for single-config generators. Keep assertions enabled
# in Release by replacing the usual -DNDEBUG flags with -O3 alone.
set(CMAKE_BUILD_TYPE Release CACHE INTERNAL "")
set(CMAKE_CXX_FLAGS "-Wall -Wextra -pedantic -Werror -fsanitize=undefined -fsanitize=address" CACHE INTERNAL "")
set(CMAKE_CXX_FLAGS_RELEASE -O3 CACHE INTERNAL "")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE INTERNAL "")
