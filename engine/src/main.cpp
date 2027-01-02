#include <iostream>

#include "library/types.hpp"

int main() {
  std::cout << "hft-library-engine v0.1.0 initialized at "
            << library::now_unix_ns() << " ns\n";
  return 0;
}
