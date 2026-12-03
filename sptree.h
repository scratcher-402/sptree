#pragma once

#ifdef EDITOR
typedef int TreeElement_t;
#define SPTREE_IMPLEMENTATION
#endif

#include <stdio.h>
#include <stdbool.h>
#include "lib/spdebug2/spdebug.h"

typedef struct TreeNode {
    struct TreeNode* parent;
    struct TreeNode* left;
    struct TreeNode* right;
    TreeElement_t el;
} TreeNode;

typedef enum {
    TREE_OK = 0,
    TREE_ERR_ALLOC,
    TREE_ERR_ATTACH,
    TREE_ERR_DETACH,
    TREE_ERR_INVALID_PARAM,
    TREE_ERR_PARSE,
    TREE_ERR_DUMP,
    TREE_ERR_WRITE,
    TREE_ERR_WALK,
} TreeError;

typedef enum {
    TREE_ATTACH_AUTO,
    TREE_ATTACH_LEFT,
    TREE_ATTACH_RIGHT,
} TreeAttachMode;

typedef enum {
    TWS_PRE,
    TWS_IN,
    TWS_POST,
    TWS_EMPTY,
} TreeWalkStatus;

typedef enum {
    TWD_LEFT,
    TWD_RIGHT,
    TWD_UP,
    TWD_QUIT,
} TreeWalkDirection;

// The node type is calculated as a bitmask (bitwise OR of TNT_LEFT, TNT_RIGHT and TNT_PARENT)
// depending on whether the node has a left child, a right child or a parent.
typedef enum {
    TNT_NONE = 0,
    TNT_LEFT = 1,
    TNT_RIGHT = 1 << 2,
    TNT_PARENT = 1 << 4,
} TreeNodeType;

// Handler types for tree_walk and tree_custom_walk
typedef int (*TreeWalkHandler_t)(TreeNode* node, TreeWalkStatus status, size_t depth);
typedef int (*TreeCustomWalkHandler_t)(TreeNode* node, TreeWalkDirection* direction, TreeNodeType type, size_t depth);
typedef int (*TreeWalkRHandler_t)(TreeNode* node, TreeWalkStatus status, size_t depth, void* arg);
typedef int (*TreeCustomWalkRHandler_t)(TreeNode* node, TreeWalkDirection* direction, TreeNodeType type, size_t depth, void* arg);

// Function types for (De-)serialization and destruction
typedef int (*NodeSerializer_t)(TreeElement_t* el, FILE* file);
typedef int (*NodeDeserializer_t)(const char** strp, TreeElement_t* el);
typedef void (*NodeDestructor_t)(TreeElement_t* el);
typedef int (*NodeDotSerializer_t)(TreeElement_t* el, FILE* file);

// You must provide your own implementation of these functions based on your type.
// tree_element_destroy can be NULL.
extern const NodeSerializer_t tree_element_serialize;
extern const NodeDeserializer_t tree_element_deserialize;
extern const NodeDestructor_t tree_element_destroy;
extern const NodeDotSerializer_t tree_element_dot_serialize;

TreeError tree_new_node(TreeNode** node_ptr, TreeElement_t* elem);

TreeError tree_attach(TreeNode* parent, TreeNode* child, TreeAttachMode mode);
TreeError tree_detach(TreeNode* child);

TreeNodeType tree_get_type(TreeNode* node);
bool tree_is_leaf(TreeNode* node);
bool tree_is_empty(TreeNode* node);
size_t tree_get_depth(TreeNode* root);

TreeError tree_dump(TreeNode* root, FILE* file);
TreeError tree_dot_dump(TreeNode* node);
TreeError tree_parse(TreeNode** root, const char* str);

TreeError tree_copy(TreeNode* root, TreeNode** copy_root);

void tree_free(TreeNode** node_ptr);

TreeError tree_get_parent(TreeNode* node, TreeNode** target_ptr);
TreeError tree_get_left(TreeNode* node, TreeNode** target_ptr);
TreeError tree_get_right(TreeNode* node, TreeNode** target_ptr);

int tree_walk(TreeNode* root, TreeWalkHandler_t handler);
int tree_walk_r(TreeNode* root, TreeWalkRHandler_t handler, void* arg);
int tree_custom_walk(TreeNode* root, TreeCustomWalkHandler_t handler);
int tree_custom_walk_r(TreeNode* root, TreeCustomWalkRHandler_t handler, void* arg);

void tree_verify(TreeNode* node);

int tree_serialize_int(int* num, FILE* file);
int tree_deserialize_int(const char** strp, int* num);

#ifdef SPTREE_IMPLEMENTATION

static const size_t max_nodes_count = 1000000;

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>
#include <sys/param.h>

TreeError tree_new_node(TreeNode** node_ptr, TreeElement_t* el) {
    assert(node_ptr != NULL);

    TreeNode* node = (TreeNode*)calloc(1, sizeof(TreeNode));
    if (!node) {
        $errno;
        $err("[tree_new_node] Couldn't allocate new node");
        return TREE_ERR_ALLOC;
    }

    if (el != NULL) memcpy(&node->el, el, sizeof(TreeElement_t));
    *node_ptr = node;

    return TREE_OK;
}

TreeError tree_attach(TreeNode* parent, TreeNode* child, TreeAttachMode mode) {
    assert(parent != NULL);
    assert(child != NULL);

    TreeError err = TREE_OK;

    switch (mode) {
        case TREE_ATTACH_AUTO:

            err = tree_attach(parent, child, TREE_ATTACH_LEFT);
            if (!err) return TREE_OK;

            if (err == TREE_ERR_ATTACH) {
                err = tree_attach(parent, child, TREE_ATTACH_RIGHT);
                return err;
            } else {
                return err;
            }

        case TREE_ATTACH_LEFT:
            if (parent->left != NULL) return TREE_ERR_ATTACH;
            if (child->parent != NULL) return TREE_ERR_ATTACH;
            if (parent->right == child) return TREE_ERR_ATTACH;

            parent->left = child;
            child->parent = parent;

            return TREE_OK;

        case TREE_ATTACH_RIGHT:
            if (parent->right != NULL) return TREE_ERR_ATTACH;
            if (child->parent != NULL) return TREE_ERR_ATTACH;
            if (parent->left == child) return TREE_ERR_ATTACH;

            parent->right = child;
            child->parent = parent;

            return TREE_OK;

        default:
            return TREE_ERR_INVALID_PARAM;
    }
}

TreeError tree_detach(TreeNode* child) {
    assert(child != NULL);

    if (child->parent == NULL) {
        return TREE_ERR_DETACH;
        $err("[tree_detach] Node %p has no parent", child);
    }

    TreeNode* parent = child->parent;

    if (parent->left == child) {
        parent->left = NULL;
    } else if (parent->right == child) {
        parent->right = NULL;
    } else {
        $fatal("[tree_detach] Could not find child pointer in parent node. Tree structure may be corrupted.", child);
        abort();
    }

    child->parent = NULL;

    return TREE_OK;
}

TreeNodeType tree_get_type(TreeNode* node) {
    assert(node != NULL);

    return  (node->left != NULL) | \
            ((node->right != NULL) << 1) | \
            ((node->parent != NULL) << 2);
}

bool tree_is_leaf(TreeNode* node) {
    return (node->left == NULL && node->right == NULL);
}

bool tree_is_empty(TreeNode* node) {
    return node == NULL;
}

TreeError tree_dump(TreeNode* root, FILE* file) {
    if (root == NULL) {
        fprintf(file, "nil");
        return TREE_OK;
    } else {
        TreeError err = TREE_OK;

        int ser_err = tree_element_serialize(&root->el, file);
        if (ser_err) return TREE_ERR_DUMP;
        fprintf(file, " (");

        err = tree_dump(root->left, file);
        if (err) return err;

        fprintf(file, ", ");

        err = tree_dump(root->right, file);
        if (err) return err;

        fprintf(file, ")");

        return TREE_OK;
    }
}

static inline void skip_spaces(const char** strp) {
    while (isspace(**strp)) *strp += 1;
}

static TreeError read_nil(const char** strp) {
    if (strncmp(*strp, "nil", 3) == 0) {
        *strp += 3;
        return TREE_OK;
    } else {
        return TREE_ERR_PARSE;
    }
}

static TreeError recursive_tree_parse(const char** strp, TreeNode** node_ptr) {
    skip_spaces(strp);

    TreeError err = read_nil(strp);
    if (!err) {
        *node_ptr = NULL;
        return TREE_OK;
    }

    TreeElement_t el;
    int deser_err = tree_element_deserialize(strp, &el);
    if (deser_err) return TREE_ERR_PARSE;

    TreeNode* curr_node = NULL;
    TreeNode* left = NULL;
    TreeNode* right = NULL;
    err = tree_new_node(&curr_node, &el);
    if (err) goto cleanup;

    skip_spaces(strp);
    if (**strp != '(') goto error;
    *strp += 1;

    err = recursive_tree_parse(strp, &left);
    if (err) goto error;

    skip_spaces(strp);
    if (**strp != ',') goto error;
    *strp += 1;
    skip_spaces(strp);

    err = recursive_tree_parse(strp, &right);
    if (err) goto error;

    skip_spaces(strp);
    if (**strp != ')') goto error;
    *strp += 1;

    // Attach nodes
    if (left != NULL) tree_attach(curr_node, left, TREE_ATTACH_LEFT);
    if (right != NULL) tree_attach(curr_node, right, TREE_ATTACH_RIGHT);

    *node_ptr = curr_node;
    return TREE_OK;

error:
    err = TREE_ERR_PARSE;
    goto cleanup;

cleanup:
    $err("[libsptree] parsing stopped at %.20s..., error code %d", *strp, err);
    tree_free(&curr_node);
    tree_free(&left);
    tree_free(&right);
    return err;
}

TreeError tree_parse(TreeNode** root, const char* str) {
    const char** strp = &str;

    return recursive_tree_parse(strp, root);
}

void tree_free(TreeNode** node_ptr) {
    assert(node_ptr != NULL);

    TreeNode* node = *node_ptr;
    if (node == NULL) return;

    if (node->parent != NULL) {
        tree_detach(node);
    }

    tree_free(&node->left);
    tree_free(&node->right);

    if (tree_element_destroy) tree_element_destroy(&node->el);

    free(node);
    *node_ptr = NULL;
}

static TreeError recursive_tree_dot_dump(TreeNode* node, FILE* file) {
    // Define node
    fprintf(file, "Node%p [shape=box, style=rounded, label=< ", node);
    tree_element_dot_serialize(&node->el, file);
    fprintf(file, " >];\n");

    TreeError err = TREE_OK;

    if (node->left) {
        fprintf(file, "Node%p -> Node%p;\n", node, node->left);
        err = recursive_tree_dot_dump(node->left, file);
        if (err) return err;
    }

    if (node->right) {
        fprintf(file, "Node%p -> Node%p;\n", node, node->right);
        err = recursive_tree_dot_dump(node->right, file);
        if (err) return err;
    }

    return TREE_OK;
}

TreeError tree_dot_dump(TreeNode* node) {
    assert(node != NULL);

    TreeNode* root = node;
    while (root->parent != NULL) root = root->parent;

    FILE* file = fopen("tree_dump.dot", "w");
    if (!file) {
        $errno;
        $err("[tree_dot_dump] Error while opening file");
        return TREE_ERR_WRITE;
    }

    fprintf(file,   "digraph Tree {\n"
                    "nodesep=0.5;\n"
    );

    TreeError err = recursive_tree_dot_dump(root, file);
    if (err) return err;

    fprintf(file, "};\n");

    fclose(file);

    return TREE_OK;
}

size_t tree_get_depth(TreeNode* root) {
    if (root == 0) return 0;

    return  MAX(tree_get_depth(root->left),
            tree_get_depth(root->right)) + 1;
}

#define DEFINE_GET_FUNC(type) TreeError tree_get_##type(TreeNode* node, TreeNode** target_ptr) { \
                                assert(node != NULL); \
                                assert(target_ptr != NULL); \
                                \
                                if (node->type == NULL) return TREE_ERR_WALK; \
                                \
                                *target_ptr = node->type; \
                                return TREE_OK; \
                            }

DEFINE_GET_FUNC(parent);
DEFINE_GET_FUNC(left);
DEFINE_GET_FUNC(right);

static int recursive_tree_walk(TreeNode* node, size_t depth, TreeWalkHandler_t handler) {
    int err = 0;

    if (node == NULL) {
        return handler(NULL, TWS_EMPTY, depth);
    } else {
        handler(node, TWS_PRE, depth);

        err = recursive_tree_walk(node->left, depth + 1, handler);
        if (err) return err;

        handler(node, TWS_IN, depth);

        err = recursive_tree_walk(node->right, depth + 1, handler);
        if (err) return err;

        handler(node, TWS_POST, depth);
    }

    return 0;
}

int tree_walk(TreeNode* root, TreeWalkHandler_t handler) {
    return recursive_tree_walk(root, 0, handler);
}

static int recursive_tree_walk_r(TreeNode* node, size_t depth, TreeWalkRHandler_t handler, void* arg) {
    int err = 0;

    if (node == NULL) {
        return handler(NULL, TWS_EMPTY, depth, arg);
    } else {
        handler(node, TWS_PRE, depth, arg);

        err = recursive_tree_walk_r(node->left, depth + 1, handler, arg);
        if (err) return err;

        handler(node, TWS_IN, depth, arg);

        err = recursive_tree_walk_r(node->right, depth + 1, handler, arg);
        if (err) return err;

        handler(node, TWS_POST, depth, arg);
    }

    return 0;
}

int tree_walk_r(TreeNode* root, TreeWalkRHandler_t handler, void* arg) {
    return recursive_tree_walk_r(root, 0, handler, arg);
}

static int recursive_custom_walk(TreeNode* node, size_t depth, TreeCustomWalkHandler_t handler) {
    TreeWalkDirection dir = TWD_QUIT;
    TreeNodeType type = tree_get_type(node);

    if (node == NULL) {
        return handler(NULL, &dir, type, depth);
    }

    int err = handler(node, &dir, type, depth);
    if (err) return err;

    switch (dir) {
        case TWD_LEFT:
            return recursive_custom_walk(node->left, depth + 1, handler);

        case TWD_RIGHT:
            return recursive_custom_walk(node->right, depth + 1, handler);

        case TWD_UP:
            return recursive_custom_walk(node->parent, depth - 1, handler);

        case TWD_QUIT:
            return 0;

        default:
            $err("[recursive_custom_walk] Invalid value passed for tree walk direction");
            return 1;
    }

    return 0;
}

int tree_custom_walk(TreeNode* root, TreeCustomWalkHandler_t handler) {
    return recursive_custom_walk(root, 0, handler);
}

static int recursive_custom_walk_r(TreeNode* node, size_t depth, TreeCustomWalkRHandler_t handler, void* arg) {
    TreeWalkDirection dir = TWD_QUIT;
    TreeNodeType type = tree_get_type(node);

    if (node == NULL) {
        return handler(NULL, &dir, type, depth, arg);
    }

    int err = handler(node, &dir, type, depth, arg);
    if (err) return err;

    switch (dir) {
        case TWD_LEFT:
            return recursive_custom_walk_r(node->left, depth + 1, handler, arg);

        case TWD_RIGHT:
            return recursive_custom_walk_r(node->right, depth + 1, handler, arg);

        case TWD_UP:
            return recursive_custom_walk_r(node->parent, depth - 1, handler, arg);

        case TWD_QUIT:
            return 0;

        default:
            $err("[recursive_custom_walk] Invalid value passed for tree walk direction");
            return 1;
    }

    return 0;
}

int tree_custom_walk_r(TreeNode* root, TreeCustomWalkRHandler_t handler, void* arg) {
    return recursive_custom_walk_r(root, 0, handler, arg);
}

void tree_verify_fail(TreeNode* node, const char* comment, const char* expr) {
    $raw;
    $fatal("VERIFY FAILED for node %p\n", node);
    $fatal("    Comment: %s\n", comment);
    if (expr) {
        $fatal("    Expected this expression to be true:\n");
        $fatal("        %s\n", expr);
    }
    $endraw;
    abort();
}

#define tree_verify_check(node, expr, comment) if (!(expr)) tree_verify_fail((node), (comment), #expr);

static int tree_verify_walk_handler(TreeNode* node, TreeWalkStatus status, size_t depth) {
    if (status == TWS_PRE) {
        tree_verify_check(node, depth < max_nodes_count, "If the depth is too much, the tree may have loops.");

        if (!tree_is_leaf(node)) {
            tree_verify_check(node, node->left != node->right, "Left and right children can't be the same");

            if (node->parent != NULL) {
                tree_verify_check(node, node->left != node->parent, "Check for 'parent -> child -> parent' loop");
                tree_verify_check(node, node->right != node->parent, "Check for 'parent -> child -> parent' loop");
            }

            if (node->left != NULL) {
                tree_verify_check(node, node->left->parent == node, "parent field of left child should be correct");
            }

            if (node->right != NULL) {
                tree_verify_check(node, node->right->parent == node, "parent field of right child should be correct");
            }
        }
    }

    return 0;
}

void tree_verify(TreeNode* node) {
    tree_verify_check(node, node != NULL, "Node is not null");

    // Find root
    TreeNode* root = node;
    size_t depth = 0;
    while (1) {
        if (root->parent == NULL) break;

        root = root->parent;
        depth++;

        if (depth >= max_nodes_count) tree_verify_fail(root, "Could not find a root node", NULL);
    }

    tree_walk(root, tree_verify_walk_handler);
}

TreeError tree_copy(TreeNode* root, TreeNode** copy_root) {
    assert(root != NULL);
    assert(copy_root != NULL);

    TreeError err = tree_new_node(copy_root, &root->el);
    if (err) return err;

    if (root->left) {
        TreeNode* left_copy = NULL;

        err = tree_copy(root->left, &left_copy);
        if (err) return err;

        err = tree_attach(*copy_root, left_copy, TREE_ATTACH_LEFT);
        if (err) return err;
    }

    if (root->right) {
        TreeNode* right_copy = NULL;

        err = tree_copy(root->right, &right_copy);
        if (err) return err;

        err = tree_attach(*copy_root, right_copy, TREE_ATTACH_RIGHT);
        if (err) return err;
    }

    return 0;
}

/* Serialize/deserialize functions for int */

int tree_serialize_int(int* num, FILE* file) {
    int result = fprintf(file, "%d", *num);
    if (result == EOF) {
        $errno;
        $err("[tree_serialize_int] Error while writing integer to file");
        return debug_saved_errno;
    }

    return 0;
}

int tree_deserialize_int(const char** strp, int* num) {
    char* num_end = NULL;

    long long_num = strtol(*strp, &num_end, 10);

    if (*strp == num_end) return TREE_ERR_PARSE;
    if (long_num > INT_MAX || long_num < INT_MIN) {
        $err("[tree_deserialize_int] Passed integer is too big");
        return TREE_ERR_PARSE;
    }

    *num = (int)long_num;
    *strp = num_end;
    return TREE_OK;
}

#endif
