#ifndef __VPP__
#define __VPP__

typedef struct node_ node_t;
typedef struct task_ task_t;
typedef struct vector_lckf_t pkt_vector_t;
typedef struct pkt_block_ pkt_block_t;
typedef struct event_dispatcher_ event_dispatcher_t;

 class Interface;

typedef void (*vpp_node_processing_fn_ptr) (pkt_block_t *);

typedef struct vpp_node_ {

    pkt_vector_t *pkt_vector;
    task_t *pkt_processing_task;
    event_dispatcher_t *scheduler;
    vpp_node_processing_fn_ptr vpp_node_processing_fn;

} vpp_node_t;

#endif 