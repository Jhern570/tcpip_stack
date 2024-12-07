#ifndef __VRF__
#define __VRF__

#include "../utils.h"

typedef struct node_ node_t;
typedef struct graph_ graph_t;

#define VRF_NAME_LEN    32
#define VRF_CNAME_LEN (NODE_NAME_SIZE + 1 + VRF_NAME_LEN)

node_t *
create_graph_vrf_node (node_t *node, const c_string vrf_name);


#endif 