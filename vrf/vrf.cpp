#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <memory.h>
#include <memory>
#include <ctype.h>
#include "../configdb.h"
#include "../graph.h"
#include "../tcp_ip_trace.h"
#include "../FireWall/acl/acldb.h"
#include "../packet-tracer/packet_tracer.h"
#include "../c-hashtable/hashtable.h"
#include "../Interface/InterfaceUApi.h"
#include "../Tracer/tracer.h"
#include "vrf.h"

extern void tcp_ip_register_default_l3_pkt_trap_rules(node_t *node);
extern void node_init_udp_socket(node_t *node);
extern void dp_pkt_recvr_job_cbk(event_dispatcher_t *ev_dis, void *pkt, uint32_t pkt_size);
extern void  dp_pkt_xmit_intf_job_cbk (event_dispatcher_t *ev_dis, void *pkt, uint32_t pkt_size);
extern struct hashtable *object_network_create_new_ht() ;
extern struct hashtable *object_group_create_new_ht() ;
extern void init_nfc_layer2_proto_reg_db2(node_t *node);
extern int debug_dp_bits_to_str (char *buffer, uint64_t bits) ;

node_t *
create_graph_vrf_node (node_t *node,  const c_string vrf_name)  {

    char file_name[64];
    char ev_dis_name[EV_DIS_NAME_LEN];
    char vrf_cname[VRF_CNAME_LEN];

    snprintf (vrf_cname, VRF_CNAME_LEN, "%s.%s", node->node_name, vrf_name);

    node_t *vrf_node = new node_t;
    string_copy((char *)vrf_node->node_name, vrf_cname, NODE_NAME_SIZE);
    vrf_node->node_name[NODE_NAME_SIZE -1] = '\0';

    node_init_udp_socket(vrf_node);

    init_node_nw_prop(vrf_node, &vrf_node->node_nw_prop);

    vrf_node->spf_data = NULL;

    tcp_ip_init_node_log_info(vrf_node);

    /* Initialize Control Plane Tracers*/
    memset(file_name, 0, sizeof(file_name));
    sprintf(file_name, "logs/%s-cp.txt", vrf_node->node_name);
    vrf_node->cptr = tracer_init (vrf_node->node_name, file_name, vrf_node->node_name, STDOUT_FILENO,  0 );
    tracer_enable_file_logging (vrf_node->cptr, true);

    /* Initialize Data Plane Tracers*/
    memset(file_name, 0, sizeof(file_name));
    sprintf(file_name, "logs/%s-dp.txt", vrf_node->node_name);
    vrf_node->dptr = tracer_init (vrf_node->node_name, file_name, vrf_node->node_name, STDOUT_FILENO, debug_dp_bits_to_str );
    tracer_enable_file_logging (vrf_node->dptr, true);

    /* L3 pkt trapping to application is implemented using Netfilter hooks built over NFC*/
	nf_init_netfilters(&vrf_node->nf_hook_db);
    tcp_ip_register_default_l3_pkt_trap_rules(vrf_node);
    
    /* L2 pkt trapping to application is implemented using pure NFCs only*/
    init_nfc_layer2_proto_reg_db2(vrf_node);

    vrf_node->print_buff = (unsigned char *)calloc(1, NODE_PRINT_BUFF_LEN);

    init_glthread(&vrf_node->access_lists_db);
    init_glthread(&vrf_node->prefix_lst_db);
    vrf_node->object_network_ght = object_network_create_new_ht();
    vrf_node->object_group_ght = object_group_create_new_ht();
    init_glthread(&vrf_node->graph_glue);
    
    /* Start Control plane Thread/Scheduler */
    snprintf (ev_dis_name, EV_DIS_NAME_LEN, "CP-%s", vrf_node->node_name);
    event_dispatcher_init(&vrf_node->ev_dis, (const char *)ev_dis_name);
    event_dispatcher_run(&vrf_node->ev_dis);
    vrf_node->ev_dis.app_data = (void *)vrf_node;

    /* Start Data Path Thread/Scheduler */
    snprintf (ev_dis_name, EV_DIS_NAME_LEN, "DP-%s", vrf_node->node_name);
    event_dispatcher_init(&vrf_node->dp_ev_dis, (const char *)ev_dis_name);
    event_dispatcher_run(&vrf_node->dp_ev_dis);
    vrf_node->dp_ev_dis.app_data = (void *)vrf_node;
    init_pkt_q(&vrf_node->dp_ev_dis, &vrf_node->dp_recvr_pkt_q, dp_pkt_recvr_job_cbk);
    init_pkt_q(&vrf_node->dp_ev_dis, &vrf_node->cp_to_dp_xmit_intf_pkt_q, dp_pkt_xmit_intf_job_cbk);

    /* Start Object purger Thread/Scheduler */
    snprintf (ev_dis_name, EV_DIS_NAME_LEN, "Purger-%s", vrf_node->node_name);
    event_dispatcher_init(&vrf_node->purger_ev_dis, (const char *)ev_dis_name);
    event_dispatcher_run(&vrf_node->purger_ev_dis);
    vrf_node->purger_ev_dis.app_data = (void *)vrf_node;

    /* Start Control Plane Timer */
    vrf_node->cp_wt = init_wheel_timer(60, 1, TIMER_SECONDS);
    wt_set_user_data(vrf_node->cp_wt, EV(node));
    start_wheel_timer(vrf_node->cp_wt);

    /* Start DP Timer */
    vrf_node->dp_wt = init_wheel_timer(60, 1, TIMER_SECONDS);
    wt_set_user_data(vrf_node->dp_wt, EV_DP(node));
    start_wheel_timer(vrf_node->dp_wt);

    pkt_tracer_init (&vrf_node->pkt_tracer);
    
    node_config_db_init (vrf_node);
    return vrf_node;
}