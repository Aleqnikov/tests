#include "vfy/verifier/verifier.hpp"

int main(int argc, char* argv[])
{
    vfy::Verifier verifier;
    return verifier.run(argc, argv);
}
