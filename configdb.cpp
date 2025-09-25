/*
 * =====================================================================================
 *
 *       Filename:  configdb.cpp
 *
 *    Description:  This file defines the routines and structures for config commit in postresql db
 *
 *        Version:  1.0
 *        Created:  01/28/2023 10:31:25 PM
 *       Revision:  none
 *       Compiler:  gcc
 *
 *         Author:  ABHISHEK SAGAR (), sachinites@gmail.com
 *   Organization:  Juniper Networks
 *
 * =====================================================================================
 */

#include <ctype.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "PostgresLibpq/postgresLib.h"
#include "CLIBuilder/libcli.h"
#include "graph.h"

#define DISABLE_CONFIGDB    return
#define PARAM_F_LIST 256

// Helper function for strndup if not available
static char* my_strndup(const char* src, size_t len) {
    char* dst = (char*)malloc(len + 1);
    if (dst) {
        strncpy(dst, src, len);
        dst[len] = '\0';
    }
    return dst;
}

void 
node_config_db_init (node_t *node) {

    int i = 0;
    PGconn* conn;
    PGresult* sql_query_result;
    unsigned char db_name[128];
    unsigned char user_name[128];
    unsigned char sql_query[256];
    unsigned char node_name[NODE_NAME_SIZE];

    if (node->conn) return;

    DISABLE_CONFIGDB;

    assert ( (NODE_NAME_SIZE + strlen ("dbuser")) <= sizeof(user_name));
    assert ( (NODE_NAME_SIZE + strlen ("db")) <= sizeof(db_name));

    memset (db_name, 0, sizeof(db_name));
    memset (sql_query, 0, sizeof(sql_query));
    memset (user_name, 0, sizeof(user_name));
    memset (node_name, 0, sizeof(node_name));

    do {
        node_name[i] = tolower (node->node_name[i]);
        i++;
    } while (i < NODE_NAME_SIZE);

    node_name[NODE_NAME_SIZE - 1] = '\0';

    /* Create new DB user <node-name>-dbuser*/
    snprintf (user_name, sizeof(user_name),  "%sdbuser", node_name );

    assert(postgresql_create_new_user(NULL, user_name) != PGSQL_FAILED);

    /* Establish database connection for user <node-name>-dbuser */
    conn = postgres_get_user_connection(NULL,  "postgres");
    assert(conn);

    /* Create new DB - <node-name>-db*/
    snprintf (db_name, sizeof(db_name), "%sdb", node_name);
    assert(postgresql_create_new_database(NULL, db_name) != PGSQL_FAILED);

    /* Assigned DB <node-name>-db to user <node-name>-dbuser with all privileges*/
    assert (postgresql_database_assign_user (conn, user_name, db_name) != PGSQL_FAILED);

  /* Get rid of the superuser 'postgres' connection, re-establish the new connection for new user 
        with db-name also included as a paramater*/
    PQfinish(conn);
    snprintf (sql_query, sizeof(sql_query), 
                 "host=localhost user=%s dbname=%s password=%s",  user_name, db_name, user_name);

    node->conn = PQconnectdb(sql_query);

    assert(PQstatus(node->conn) == CONNECTION_OK);

    /* Now Delete Table <node-name>-config if exist*/
    snprintf (sql_query, sizeof(sql_query), 
                    "select tablename from  pg_catalog.pg_tables where tablename = '%sconfig' ",
                    node_name);
    
    sql_query_result = PQexec(node->conn, sql_query);

    if (PQntuples(sql_query_result) == 1) {

        /* Table Exist already, drop the table*/
        PQclear(sql_query_result);
        snprintf (sql_query, sizeof(sql_query), "drop table %sconfig ", node_name);
        sql_query_result = PQexec(node->conn, sql_query);
        assert (PQresultStatus(sql_query_result) == PGRES_COMMAND_OK);
    }
    PQclear(sql_query_result);
    
      /* Create new table*/
    snprintf (sql_query, sizeof(sql_query),
                    "create table %sconfig ( statement CHAR(256) PRIMARY KEY NOT NULL )", 
                    node_name);

    sql_query_result = PQexec(node->conn, sql_query);
    assert (PQresultStatus(sql_query_result) == PGRES_COMMAND_OK);
    PQclear(sql_query_result);
}

static void PRINT_SPACE(int i) { for (int j = 0; j < i; j++)  cprintf(" ");   }

// Helper function to build proper XML with opening and closing tags
static void build_xml_content(Stack_t *tlv_stack, char *xml_content, size_t max_size) {
    tlv_struct_t *tlv = NULL;
    char tag_stack[MAX_CMD_TREE_DEPTH][64]; // Stack to track opened tags
    int tag_depth = 0;
    int list_item_depth = -1; // Track depth of current list item
    
    memset(xml_content, 0, max_size);
    
    // Generate the XML content with proper opening and closing tags
    TLV_LOOP_STACK_BEGIN(tlv_stack, tlv){
        switch (tlv->tlv_type) {
            case TLV_TYPE_NORMAL:
                // For NORMAL type: use leaf_id as tag name and value as content
                // Add indentation based on current nesting depth
                for (int j = 0; j < tag_depth; j++) {
                    strcat(xml_content, "  ");
                }
                
                // Add opening tag with leaf_id
                strcat(xml_content, "<");
                strcat(xml_content, (char*)tlv->leaf_id);
                strcat(xml_content, ">");
                
                // Add the value as content
                strcat(xml_content, (char*)tlv->value);
                
                // Add closing tag immediately (leaf nodes)
                strcat(xml_content, "</");
                strcat(xml_content, (char*)tlv->leaf_id);
                strcat(xml_content, ">\n");
                break;
                
            case TLV_TYPE_CMD_NAME:
                // Check if this is a list item that needs to close previous instance
                if ((tlv->flags & PARAM_F_LIST) && list_item_depth >= 0) {
                    // Check if we're starting a new instance of the same list item
                    if (strcmp(tag_stack[list_item_depth], (char*)tlv->value) == 0) {
                        // Close the previous list item instance
                        for (int k = tag_depth - 1; k >= list_item_depth; k--) {
                            for (int m = 0; m < k; m++) {
                                strcat(xml_content, "  ");
                            }
                            strcat(xml_content, "</");
                            strcat(xml_content, tag_stack[k]);
                            strcat(xml_content, ">\n");
                        }
                        // Reset depth to list item level
                        tag_depth = list_item_depth;
                    }
                }
                
                // Add indentation based on current nesting depth
                for (int j = 0; j < tag_depth; j++) {
                    strcat(xml_content, "  ");
                }
                
                // Add opening tag
                strcat(xml_content, "<");
                strcat(xml_content, (char*)tlv->value);
                strcat(xml_content, ">\n");
                
                // Store tag for closing later
                if (tag_depth < MAX_CMD_TREE_DEPTH) {
                    strcpy(tag_stack[tag_depth], (char*)tlv->value);
                    
                    // Track list item depth
                    if (tlv->flags & PARAM_F_LIST) {
                        if (list_item_depth == -1) {
                            list_item_depth = tag_depth;
                        }
                    }
                    
                    tag_depth++;
                }
                break;
        }
    } TLV_LOOP_END;
    
    // Add closing tags in reverse order (only for CMD_NAME types)
    for (int j = tag_depth - 1; j >= 0; j--) {
        // Add indentation
        for (int k = 0; k < j; k++) {
            strcat(xml_content, "  ");
        }
        strcat(xml_content, "</");
        strcat(xml_content, tag_stack[j]);
        strcat(xml_content, ">\n");
    }
}

// Helper function to extract tag hierarchy from XML content
static void extract_tag_hierarchy(const char *xml_content, char tags[][64], int *tag_count) {
    char *content_copy = strdup(xml_content);
    char *line = strtok(content_copy, "\n");
    *tag_count = 0;
    
    while (line != NULL && *tag_count < MAX_CMD_TREE_DEPTH) {
        // Skip whitespace
        while (*line == ' ' || *line == '\t') line++;
        
        // Check if it's an opening tag
        if (*line == '<' && *(line + 1) != '/') {
            char *tag_start = line + 1;
            char *tag_end = strchr(tag_start, '>');
            if (tag_end != NULL) {
                int tag_len = tag_end - tag_start;
                if (tag_len < 64) {
                    strncpy(tags[*tag_count], tag_start, tag_len);
                    tags[*tag_count][tag_len] = '\0';
                    (*tag_count)++;
                }
            }
        }
        line = strtok(NULL, "\n");
    }
    free(content_copy);
}

// Helper function to find common ancestor depth between two tag hierarchies
static int find_common_ancestor_depth(char existing_tags[][64], int existing_count, 
                                     char new_tags[][64], int new_count) {
    int common_depth = 0;
    int min_count = (existing_count < new_count) ? existing_count : new_count;
    
    for (int i = 0; i < min_count; i++) {
        if (strcmp(existing_tags[i], new_tags[i]) == 0) {
            common_depth++;
        } else {
            break;
        }
    }
    return common_depth;
}

// Helper function to extract content inside a specific tag
static void extract_tag_content(const char *xml_content, const char *tag_name, char *content, size_t max_size) {
    char open_tag[128], close_tag[128];
    snprintf(open_tag, sizeof(open_tag), "<%s>", tag_name);
    snprintf(close_tag, sizeof(close_tag), "</%s>", tag_name);
    
    char *start = strstr(xml_content, open_tag);
    if (start != NULL) {
        start += strlen(open_tag);
        char *end = strstr(start, close_tag);
        if (end != NULL) {
            size_t content_len = end - start;
            if (content_len < max_size - 1) {
                strncpy(content, start, content_len);
                content[content_len] = '\0';
                // Remove leading/trailing whitespace
                while (*content == '\n' || *content == ' ' || *content == '\t') {
                    memmove(content, content + 1, strlen(content));
                }
                int len = strlen(content);
                while (len > 0 && (content[len-1] == '\n' || content[len-1] == ' ' || content[len-1] == '\t')) {
                    content[--len] = '\0';
                }
            }
        }
    }
}

// Helper function to merge XML configurations at common ancestor point
static void merge_xml_config(node_t *node, const char *xml_filename, const char *new_xml_content) {
    FILE *xml_file = NULL;
    FILE *temp_file = NULL;
    char temp_filename[256];
    char file_content[4096];
    int file_exists = 0;
    
    snprintf(temp_filename, sizeof(temp_filename), "%s.tmp", xml_filename);
    
    // Check if file exists
    xml_file = fopen(xml_filename, "r");
    if (xml_file != NULL) {
        file_exists = 1;
        fclose(xml_file);
    }
    
    // Create or update the XML file
    if (!file_exists) {
        // Create new file with ROOT wrapper
        xml_file = fopen(xml_filename, "w");
        if (xml_file == NULL) {
            cprintf("Error: Unable to create XML file %s\n", xml_filename);
            return;
        }
        
        fprintf(xml_file, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
        fprintf(xml_file, "<configuration>\n");
        fprintf(xml_file, "<ROOT>\n");
        fprintf(xml_file, "%s", new_xml_content);
        fprintf(xml_file, "</ROOT>\n");
        fprintf(xml_file, "</configuration>\n");
        
        fclose(xml_file);
        cprintf("XML configuration created in %s\n", xml_filename);
    } else {
        // Read existing file content
        xml_file = fopen(xml_filename, "r");
        if (xml_file == NULL) {
            cprintf("Error: Unable to read existing XML file\n");
            return;
        }
        
        memset(file_content, 0, sizeof(file_content));
        fread(file_content, 1, sizeof(file_content) - 1, xml_file);
        fclose(xml_file);
        
        // Extract tag hierarchies
        char existing_tags[MAX_CMD_TREE_DEPTH][64];
        char new_tags[MAX_CMD_TREE_DEPTH][64];
        int existing_count = 0, new_count = 0;
        
        // Find first existing configuration block
        char *first_config = strstr(file_content, "<config>");
        if (first_config != NULL) {
            char *config_end = strstr(first_config, "</config>");
            if (config_end != NULL) {
                char existing_config[1024];
                int config_len = config_end - first_config + strlen("</config>");
                strncpy(existing_config, first_config, config_len);
                existing_config[config_len] = '\0';
                extract_tag_hierarchy(existing_config, existing_tags, &existing_count);
            }
        }
        
        extract_tag_hierarchy(new_xml_content, new_tags, &new_count);
        
        // Find common ancestor depth
        int common_depth = find_common_ancestor_depth(existing_tags, existing_count, new_tags, new_count);
        
        if (common_depth > 0 || file_exists) {
            // Always merge if file exists, regardless of common depth
            temp_file = fopen(temp_filename, "w");
            if (temp_file == NULL) {
                cprintf("Error: Unable to create temp file for merging\n");
                return;
            }
            
            // Write header
            fprintf(temp_file, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
            fprintf(temp_file, "<configuration>\n");
            fprintf(temp_file, "<ROOT>\n");
            fprintf(temp_file, "  <config>\n");
            fprintf(temp_file, "    <node>\n");
            fprintf(temp_file, "      <node-name>%s</node-name>\n", node->node_name);
            
            // Comprehensive merging: preserve ALL existing content and add new content
            
            // Step 1: Extract and write all existing routes
            if (file_exists && strlen(file_content) > 0) {
                char *file_copy = strdup(file_content);
                char *route_search = file_copy;
                
                // Find and write all existing <route> blocks
                while ((route_search = strstr(route_search, "<route>")) != NULL) {
                    char *route_end = strstr(route_search, "</route>");
                    if (route_end) {
                        route_end += strlen("</route>");
                        
                        // Extract this route block
                        char *route_block = my_strndup(route_search, route_end - route_search);
                        
                        // Write it with proper indentation
                        char *route_line = strtok(route_block, "\n");
                        while (route_line != NULL) {
                            char *trimmed = route_line;
                            while (*trimmed == ' ' || *trimmed == '\t') trimmed++;
                            if (strlen(trimmed) > 0) {
                                // Add proper indentation based on tag depth
                                if (strstr(trimmed, "<route>") || strstr(trimmed, "</route>")) {
                                    fprintf(temp_file, "      %s\n", trimmed);
                                } else {
                                    fprintf(temp_file, "        %s\n", trimmed);
                                }
                            }
                            route_line = strtok(NULL, "\n");
                        }
                        
                        free(route_block);
                        route_search = route_end;
                    } else {
                        break;
                    }
                }
                
                free(file_copy);
            }
            
            // Step 2: Add new route if this is a route configuration
            int is_route_config = (strstr(new_xml_content, "<route>") != NULL);
            if (is_route_config) {
                char *new_copy = strdup(new_xml_content);
                char *new_route_search = strstr(new_copy, "<route>");
                if (new_route_search) {
                    char *new_route_end = strstr(new_route_search, "</route>");
                    if (new_route_end) {
                        new_route_end += strlen("</route>");
                        char *new_route_block = my_strndup(new_route_search, new_route_end - new_route_search);
                        
                        // Write new route with proper indentation
                        char *new_route_line = strtok(new_route_block, "\n");
                        while (new_route_line != NULL) {
                            char *new_trimmed = new_route_line;
                            while (*new_trimmed == ' ' || *new_trimmed == '\t') new_trimmed++;
                            if (strlen(new_trimmed) > 0) {
                                // Add proper indentation based on tag depth
                                if (strstr(new_trimmed, "<route>") || strstr(new_trimmed, "</route>")) {
                                    fprintf(temp_file, "      %s\n", new_trimmed);
                                } else {
                                    fprintf(temp_file, "        %s\n", new_trimmed);
                                }
                            }
                            new_route_line = strtok(NULL, "\n");
                        }
                        
                        free(new_route_block);
                    }
                }
                free(new_copy);
            }
            
            // Step 3: Handle interface/VLAN configurations
            int is_interface_config = (strstr(new_xml_content, "<interface>") != NULL);
            int has_existing_interface = (file_exists && strstr(file_content, "<interface>") != NULL);
            
            if (is_interface_config || has_existing_interface) {
                fprintf(temp_file, "      <interface>\n");
                
                int existing_vlans = 0;
            
            // Extract new VLAN ID for comparison
            char new_vlan_id[64] = {0};
            char *new_copy = strdup(new_xml_content);
            char *new_vlan_id_search = strstr(new_copy, "<vlan-id>");
            if (new_vlan_id_search) {
                char *new_vlan_id_end = strstr(new_vlan_id_search, "</vlan-id>");
                if (new_vlan_id_end) {
                    char *id_start = new_vlan_id_search + strlen("<vlan-id>");
                    int id_len = new_vlan_id_end - id_start;
                    if (id_len < sizeof(new_vlan_id) - 1) {
                        strncpy(new_vlan_id, id_start, id_len);
                        new_vlan_id[id_len] = '\0';
                    }
                }
            }
            
            int merged_with_existing = 0;
            
            // Extract and process existing VLANs, merging with same VLAN ID
            if (file_exists && strlen(file_content) > 0) {
                char *file_copy = strdup(file_content);
                char *vlan_search = file_copy;
                
                // Find and process all existing <vlan> blocks
                while ((vlan_search = strstr(vlan_search, "<vlan>")) != NULL) {
                    char *vlan_end = strstr(vlan_search, "</vlan>");
                    if (vlan_end) {
                        vlan_end += strlen("</vlan>");
                        
                        // Extract this vlan block
                        char *vlan_block = my_strndup(vlan_search, vlan_end - vlan_search);
                        
                        // Check if this VLAN has the same ID as the new one
                        char existing_vlan_id[64] = {0};
                        char *existing_vlan_id_search = strstr(vlan_block, "<vlan-id>");
                        if (existing_vlan_id_search) {
                            char *existing_vlan_id_end = strstr(existing_vlan_id_search, "</vlan-id>");
                            if (existing_vlan_id_end) {
                                char *id_start = existing_vlan_id_search + strlen("<vlan-id>");
                                int id_len = existing_vlan_id_end - id_start;
                                if (id_len < sizeof(existing_vlan_id) - 1) {
                                    strncpy(existing_vlan_id, id_start, id_len);
                                    existing_vlan_id[id_len] = '\0';
                                }
                            }
                        }
                        
                        // If VLAN IDs match, merge the content
                        if (strlen(new_vlan_id) > 0 && strcmp(existing_vlan_id, new_vlan_id) == 0) {
                            // Write merged VLAN block with proper indentation
                            fprintf(temp_file, "        <vlan>\n");
                            fprintf(temp_file, "          <vlan-id>%s</vlan-id>\n", existing_vlan_id);
                            
                            // Write existing VLAN content (skip vlan-id lines) with proper indentation
                            char *existing_line = strtok(vlan_block, "\n");
                            while (existing_line != NULL) {
                                char *trimmed = existing_line;
                                while (*trimmed == ' ' || *trimmed == '\t') trimmed++;
                                if (strlen(trimmed) > 0 && 
                                    !strstr(trimmed, "<vlan>") && 
                                    !strstr(trimmed, "</vlan>") &&
                                    !strstr(trimmed, "<vlan-id>")) {
                                    
                                    // Add proper indentation based on tag depth
                                    if (strstr(trimmed, "<ip-address>") || strstr(trimmed, "</ip-address>")) {
                                        fprintf(temp_file, "          %s\n", trimmed);
                                    } else if (strstr(trimmed, "<intf-ip-address>") || strstr(trimmed, "<mask>")) {
                                        fprintf(temp_file, "            %s\n", trimmed);
                                    } else {
                                        fprintf(temp_file, "          %s\n", trimmed);
                                    }
                                }
                                existing_line = strtok(NULL, "\n");
                            }
                            
                            // Write new VLAN content (skip vlan and vlan-id lines) with proper indentation
                            char *new_vlan_search_inner = strstr(new_copy, "<vlan>");
                            if (new_vlan_search_inner) {
                                char *new_vlan_end_inner = strstr(new_vlan_search_inner, "</vlan>");
                                if (new_vlan_end_inner) {
                                    new_vlan_end_inner += strlen("</vlan>");
                                    char *new_vlan_block = my_strndup(new_vlan_search_inner, new_vlan_end_inner - new_vlan_search_inner);
                                    
                                    char *new_line = strtok(new_vlan_block, "\n");
                                    while (new_line != NULL) {
                                        char *new_trimmed = new_line;
                                        while (*new_trimmed == ' ' || *new_trimmed == '\t') new_trimmed++;
                                        if (strlen(new_trimmed) > 0 && 
                                            !strstr(new_trimmed, "<vlan>") && 
                                            !strstr(new_trimmed, "</vlan>") &&
                                            !strstr(new_trimmed, "<vlan-id>")) {
                                            
                                            // Add proper indentation based on tag depth
                                            if (strstr(new_trimmed, "<ip-address>") || strstr(new_trimmed, "</ip-address>")) {
                                                fprintf(temp_file, "          %s\n", new_trimmed);
                                            } else if (strstr(new_trimmed, "<intf-ip-address>") || strstr(new_trimmed, "<mask>")) {
                                                fprintf(temp_file, "            %s\n", new_trimmed);
                                            } else {
                                                fprintf(temp_file, "          %s\n", new_trimmed);
                                            }
                                        }
                                        new_line = strtok(NULL, "\n");
                                    }
                                    
                                    free(new_vlan_block);
                                }
                            }
                            
                            fprintf(temp_file, "        </vlan>\n");
                            merged_with_existing = 1;
                        } else {
                            // Different VLAN ID, write as-is with proper indentation
                            char *vlan_line = strtok(vlan_block, "\n");
                            while (vlan_line != NULL) {
                                char *trimmed = vlan_line;
                                while (*trimmed == ' ' || *trimmed == '\t') trimmed++;
                                if (strlen(trimmed) > 0) {
                                    // Add proper indentation based on tag depth
                                    if (strstr(trimmed, "<vlan>") || strstr(trimmed, "</vlan>")) {
                                        fprintf(temp_file, "        %s\n", trimmed);
                                    } else if (strstr(trimmed, "<vlan-id>") || strstr(trimmed, "<ip-address>") || strstr(trimmed, "</ip-address>")) {
                                        fprintf(temp_file, "          %s\n", trimmed);
                                    } else if (strstr(trimmed, "<intf-ip-address>") || strstr(trimmed, "<mask>")) {
                                        fprintf(temp_file, "            %s\n", trimmed);
                                    } else {
                                        fprintf(temp_file, "          %s\n", trimmed);
                                    }
                                }
                                vlan_line = strtok(NULL, "\n");
                            }
                        }
                        
                        free(vlan_block);
                        existing_vlans++;
                        vlan_search = vlan_end;
                    } else {
                        break;
                    }
                }
                
                free(file_copy);
            }
            
            // If not merged with existing, add as new VLAN
            if (!merged_with_existing) {
                char *new_vlan_search = strstr(new_copy, "<vlan>");
                if (new_vlan_search) {
                    char *new_vlan_end = strstr(new_vlan_search, "</vlan>");
                    if (new_vlan_end) {
                        new_vlan_end += strlen("</vlan>");
                        char *new_vlan_block = my_strndup(new_vlan_search, new_vlan_end - new_vlan_search);
                        
                        // Write new VLAN with proper indentation
                        char *new_vlan_line = strtok(new_vlan_block, "\n");
                        while (new_vlan_line != NULL) {
                            char *new_trimmed = new_vlan_line;
                            while (*new_trimmed == ' ' || *new_trimmed == '\t') new_trimmed++;
                            if (strlen(new_trimmed) > 0) {
                                // Add proper indentation based on tag depth
                                if (strstr(new_trimmed, "<vlan>") || strstr(new_trimmed, "</vlan>")) {
                                    fprintf(temp_file, "        %s\n", new_trimmed);
                                } else if (strstr(new_trimmed, "<vlan-id>") || strstr(new_trimmed, "<ip-address>") || strstr(new_trimmed, "</ip-address>")) {
                                    fprintf(temp_file, "          %s\n", new_trimmed);
                                } else if (strstr(new_trimmed, "<intf-ip-address>") || strstr(new_trimmed, "<mask>")) {
                                    fprintf(temp_file, "            %s\n", new_trimmed);
                                } else {
                                    fprintf(temp_file, "          %s\n", new_trimmed);
                                }
                            }
                            new_vlan_line = strtok(NULL, "\n");
                        }
                        
                        free(new_vlan_block);
                    }
                }
            }
            
                // Close interface section
                fprintf(temp_file, "      </interface>\n");
                
                free(new_copy);
            }
            
            // Write footer
            fprintf(temp_file, "    </node>\n");
            fprintf(temp_file, "  </config>\n");
            fprintf(temp_file, "</ROOT>\n");
            fprintf(temp_file, "</configuration>\n");
            
            fclose(temp_file);
            
            // Replace original with merged content
            if (remove(xml_filename) == 0 && rename(temp_filename, xml_filename) == 0) {
                cprintf("XML configuration merged in %s\n", xml_filename);
            } else {
                cprintf("Error: Could not update XML file %s\n", xml_filename);
            }
        } else {
            // No common ancestor, replace the entire content with new configuration
            temp_file = fopen(temp_filename, "w");
            if (temp_file != NULL) {
                fprintf(temp_file, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
                fprintf(temp_file, "<configuration>\n");
                fprintf(temp_file, "<ROOT>\n");
                fprintf(temp_file, "%s", new_xml_content);
                fprintf(temp_file, "</ROOT>\n");
                fprintf(temp_file, "</configuration>\n");
                
                fclose(temp_file);
                
                if (remove(xml_filename) == 0 && rename(temp_filename, xml_filename) == 0) {
                    cprintf("XML configuration replaced in %s\n", xml_filename);
                } else {
                    cprintf("Error: Could not update XML file %s\n", xml_filename);
                }
            }
        }
    }
}

// Helper function to remove specific XML configuration
static void remove_xml_config(const char *xml_filename, const char *xml_content_to_remove) {
    FILE *xml_file = NULL;
    FILE *temp_file = NULL;
    char temp_filename[256];
    char line_buffer[1024];
    char file_content[4096];
    char *xml_copy = NULL;
    char *remaining_content = NULL;
    int found_match = 0;
    
    snprintf(temp_filename, sizeof(temp_filename), "%s.tmp", xml_filename);
    
    xml_file = fopen(xml_filename, "r");
    if (xml_file == NULL) {
        cprintf("Warning: XML file %s not found, nothing to remove\n", xml_filename);
        return;
    }
    
    // Read entire file content
    memset(file_content, 0, sizeof(file_content));
    size_t bytes_read = fread(file_content, 1, sizeof(file_content) - 1, xml_file);
    fclose(xml_file);
    
    // Create a copy to work with
    xml_copy = strdup(file_content);
    
    // Remove the specific XML content
    remaining_content = strstr(xml_copy, xml_content_to_remove);
    if (remaining_content != NULL) {
        found_match = 1;
        // Replace the found content with empty string
        memmove(remaining_content, remaining_content + strlen(xml_content_to_remove), 
                strlen(remaining_content + strlen(xml_content_to_remove)) + 1);
    }
    
    if (found_match) {
        // Write the modified content back to file
        temp_file = fopen(temp_filename, "w");
        if (temp_file != NULL) {
            fprintf(temp_file, "%s", xml_copy);
            fclose(temp_file);
            
            if (remove(xml_filename) == 0 && rename(temp_filename, xml_filename) == 0) {
                cprintf("XML configuration removed from %s\n", xml_filename);
            } else {
                cprintf("Error: Could not update XML file %s\n", xml_filename);
            }
        }
    } else {
        cprintf("Warning: No matching XML configuration found in %s\n", xml_filename);
    }
    
    free(xml_copy);
}

static void 
xml_output (node_t *node, Stack_t *tlv_stack, op_mode enable_or_disable) {

    char xml_filename[256];
    char xml_content[1024];
    
    // Create XML filename based on node name
    snprintf(xml_filename, sizeof(xml_filename), "%s_config.xml", node->node_name);
    
    // Build proper XML content with opening and closing tags
    build_xml_content(tlv_stack, xml_content, sizeof(xml_content));
    
    if (enable_or_disable == CONFIG_ENABLE) {
        // Add/merge XML content to file
        merge_xml_config(node, xml_filename, xml_content);
        
    } else if (enable_or_disable == CONFIG_DISABLE) {
        // Remove XML content from file
        remove_xml_config(xml_filename, xml_content);
    }
    
    // Also print to console for debugging (optional)
    cprintf("XML Output (%s):\n", enable_or_disable == CONFIG_ENABLE ? "ENABLE" : "DISABLE");
    cprintf("%s", xml_content);
}

void
parser_config_commit_internal (void *_node, Stack_t *tlv_stack, op_mode enable_or_disable) {

    int i = 0;
    tlv_struct_t *tlv = NULL;
    PGresult *sql_query_result;
    unsigned char config_stmt[256];
    unsigned char node_name[NODE_NAME_SIZE];

    xml_output ((node_t *)_node, tlv_stack,  enable_or_disable);

    DISABLE_CONFIGDB;

    node_t *node = (node_t *)_node;

    do
    {
        node_name[i] = tolower(node->node_name[i]);
        i++;
    } while (i < NODE_NAME_SIZE);
    
    memset(config_stmt, 0, sizeof(config_stmt));

    if (enable_or_disable == CONFIG_ENABLE) {
        snprintf (config_stmt, sizeof (config_stmt),  "insert into %sconfig values ('", node_name);
    }
    else {
        snprintf (config_stmt, sizeof (config_stmt),  "delete from %sconfig where statement like '", node_name);
    }

    i = 0;

    TLV_LOOP_STACK_BEGIN(tlv_stack, tlv){

       //print_tlv_content (tlv);

        /* Skip Ist three TLVs : config node <node-name> */
        if (i < 3) {
            i++;
            continue;
        }

        switch (tlv->tlv_type) {
            case TLV_TYPE_NORMAL:
                strcat (config_stmt, tlv->value);
                strcat (config_stmt, " ");
                break;
            case TLV_TYPE_CMD_NAME:
                strcat (config_stmt, tlv->value);
                strcat (config_stmt, " ");
                break;
            default:
                assert(0);
        }

    } TLV_LOOP_END;

    if (enable_or_disable == CONFIG_ENABLE) {
        strcat (config_stmt, "')");
    }
    else {
        strcat (config_stmt, "%'");
    }

    //printf ("sql = %s\n", config_stmt);
    sql_query_result = PQexec(node->conn, config_stmt);
    assert (PQresultStatus(sql_query_result) == PGRES_COMMAND_OK);
}
