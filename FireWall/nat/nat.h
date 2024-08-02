#ifndef __NAT__
#define __NAT__

#include <stdint.h>
#include "../../tcpconst.h"
#include "../../utils.h"

typedef struct obj_nw_ obj_nw_t;
typedef struct object_group_ object_group_t;

// nat (inside,outside) static source <object-network | object-group> <mapped-ip>

typedef enum nat_addr_format_ {

    NAT_ADDR_NOT_SPECIFIED,
    NAT_ADDR_HOST,
    NAT_ADDR_OBJECT_NETWORK,
    NAT_ADDR_OBJECT_GROUP

} nat_addr_format_t;

typedef struct static_nat_config_entry {

    unsigned char inside_intf [IF_NAME_SIZE];
    unsigned char outside_intf [IF_NAME_SIZE];
    nat_addr_format_t real_src_addr_format;
    union { 
        uint32_t real_src_ip;
        obj_nw_t *real_src_obj_nw;
        object_group_t *real_src_obj_grp;
    } real_src;
    uint32_t mapped_ip;

} static_nat_config_entry_t;

/* Key of the NAT rule */
typedef struct nat_key_ {

    uint32_t inside_ifindex;
    nat_addr_format_t real_src_addr_format;
    union { 
        uint32_t real_src_ip;
        object_group_t *real_src_obj_grp;
        obj_nw_t *real_src_obj_nw;
    } real_src;
    uint8_t tcam_saddr_count;    
    uint32_t (*tcam_saddr_prefix)[MAX_PREFIX_WLDCARD_RANGE_CONVERSION_FCT];
    uint32_t (*tcam_saddr_wcard)[MAX_PREFIX_WLDCARD_RANGE_CONVERSION_FCT];

    uint16_t real_src_port_lb;
    uint16_t real_src_port_ub;
    uint8_t tcam_sport_count;
    uint16_t (*tcam_sport_prefix)[MAX_PREFIX_WLDCARD_RANGE_CONVERSION_FCT];
    uint16_t (*tcam_sport_wcard)[MAX_PREFIX_WLDCARD_RANGE_CONVERSION_FCT];

    nat_addr_format_t real_dst_addr_format;
    union {
        uint32_t real_dst_ip;
        object_group_t *real_dst_obj_grp;
        obj_nw_t *real_dst_obj_nw;
    }real_dst;
    uint8_t tcam_daddr_count;
    uint32_t (*tcam_daddr_prefix)[MAX_PREFIX_WLDCARD_RANGE_CONVERSION_FCT];
    uint32_t (*tcam_daddr_wcard)[MAX_PREFIX_WLDCARD_RANGE_CONVERSION_FCT];

    uint16_t real_dst_port_lb;
    uint16_t real_dst_port_ub;    
    uint8_t tcam_dport_count;
    uint16_t (*tcam_dport_prefix)[MAX_PREFIX_WLDCARD_RANGE_CONVERSION_FCT];
    uint16_t (*tcam_dport_wcard)[MAX_PREFIX_WLDCARD_RANGE_CONVERSION_FCT];

    uint16_t std_proto;

} nat_key_t;


typedef struct nat_action_ {

    uint32_t outside_ifindex;

    nat_addr_format_t   mapped_src_addr_format;
    union { 
        uint32_t mapped_src_ip;  
        obj_nw_t *mapped_src_obj_nw;
        object_group_t *mapped_src_obj_grp;
    } mapped_src;

    nat_addr_format_t   mapped_dst_addr_format;
    union { 
        uint32_t mapped_dst_ip;  
        obj_nw_t *mapped_dst_obj_nw;
        object_group_t *mapped_dst_obj_grp;
    } mapped_dst;

    /* Src and Dst Mapped Port */
    
} nat_action_t;

#endif 
