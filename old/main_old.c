#include <stdint.h>

typedef struct {
    uint32_t mask;
    int32_t shift;
} RouteGroup;


extern uint32_t SolveLayer2(
    const uint32_t *masks,
    uint32_t A,
    uint32_t B
);

extern uint32_t RouteLayer1(
    uint32_t source,
    uint32_t destination,
    const RouteGroup *routes,
    uint32_t count
);


const uint32_t opMasks[5] = {
    0x0000000F,     // AND
    0x00000000,     // OR
    0x000000F0,     // XOR
    0x00000000,     // NOR
    0x00000000      // NAND
};

const RouteGroup routeA[] = {
    {0x00000003,  0},
    {0x00000030, -2}
};

const RouteGroup routeB[] = {
    {0x00000003,  4},
    {0x00000030,  0}
};


int main(void)
{
    uint32_t A = 0x0F;
    uint32_t B = 0x33;

    // Solve current layer
    uint32_t X = SolveLayer2(opMasks, A, B);

    // X should now be 0x33

    // Route output into inputs for next layer
    uint32_t nextA =
        RouteLayer1(X, 0, routeA, 2);

    uint32_t nextB =
        RouteLayer1(X, 0, routeB, 2);

    // Expected:
    // X     = 0x33
    // nextA = 0x0F
    // nextB = 0x30

    while (1) {
    }
}