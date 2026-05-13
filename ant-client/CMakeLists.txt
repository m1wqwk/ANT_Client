# CMakeList.txt: проект CMake для ant-client; включите исходный код и определения,
# укажите здесь логику для конкретного проекта.
#

# Добавьте источник в исполняемый файл этого проекта.
add_executable (ant-client "ant-client.cpp" "ant-client.h")

if (CMAKE_VERSION VERSION_GREATER 3.12)
  set_property(TARGET ant-client PROPERTY CXX_STANDARD 20)
endif()

# TODO: Добавьте тесты и целевые объекты, если это необходимо.
