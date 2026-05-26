#ifndef CMS_TYPES_HPP
#define CMS_TYPES_HPP

#include <ap_int.h>
#include <hls_stream.h>

template <typename I, typename W>
struct sketch_pkt_t
{
    I item;
    W weight;
};

#endif // CMS_TYPES_HPP
