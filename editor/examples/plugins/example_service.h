#ifndef TRIFORGE_EXAMPLE_SERVICE_H
#define TRIFORGE_EXAMPLE_SERVICE_H
/* A provider/consumer-defined versioned service interface. */
typedef struct TfExampleGridV1 {
    double (*snap_to_grid)(double value,double spacing);
} TfExampleGridV1;
#endif
