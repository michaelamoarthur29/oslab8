/* mmu.c - Memory Management Simulator
 * Complete implementation of allocation/deallocation and coalescing driver.
 * Assumes parse_file() is implemented in util.c and list functions in list.c.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <ctype.h>   /* toupper */
#include <string.h>  /* strlen, strcmp */

#include "util.h"
#include "list.h"

/* Helper to uppercase the policy argument */
void TOUPPER(char * arr){
    for (size_t i = 0; i < strlen(arr); i++) {
        arr[i] = (char) toupper((unsigned char)arr[i]);
    }
}

/* Reads input file and policy flag; parse_file is implemented in util.c */
void get_input(char *args[], int input[][2], int *n, int *size, int *policy)
{
    FILE *input_file = fopen(args[1], "r");
    if (!input_file) {
        fprintf(stderr, "Error: Invalid filepath\n");
        fflush(stdout);
        exit(0);
    }

    parse_file(input_file, input, n, size);
    fclose(input_file);

    TOUPPER(args[2]);

    if ((strcmp(args[2], "-F") == 0) || (strcmp(args[2], "-FIFO") == 0))
        *policy = 1;
    else if ((strcmp(args[2], "-B") == 0) || (strcmp(args[2], "-BESTFIT") == 0))
        *policy = 2;
    else if ((strcmp(args[2], "-W") == 0) || (strcmp(args[2], "-WORSTFIT") == 0))
        *policy = 3;
    else {
        printf("usage: ./mmu <input file> -{F | B | W }  \n(F=FIFO | B=BESTFIT | W-WORSTFIT)\n");
        exit(1);
    }
}

/* Helper: choose index of block that fits for each policy
 * policy: 1=FIFO/FirstFit, 2=BestFit, 3=WorstFit
 * Returns index in freelist of chosen block or -1 if none
 */
static int find_index_for_allocation(list_t *freelist, int blocksize, int policy) {
    if (freelist == NULL) return -1;
    node_t *cur = freelist->head;
    int idx = 0;
    int chosen_idx = -1;
    int chosen_size = 0;

    while (cur != NULL) {
        int cur_size = (cur->blk->end - cur->blk->start) + 1;
        if (cur_size >= blocksize) {
            if (policy == 1) {
                /* First Fit: pick first sufficient block */
                return idx;
            } else if (policy == 2) {
                /* Best Fit: pick smallest sufficient block */
                if (chosen_idx == -1 || cur_size < chosen_size) {
                    chosen_idx = idx;
                    chosen_size = cur_size;
                }
            } else if (policy == 3) {
                /* Worst Fit: pick largest sufficient block */
                if (chosen_idx == -1 || cur_size > chosen_size) {
                    chosen_idx = idx;
                    chosen_size = cur_size;
                }
            }
        }
        cur = cur->next;
        idx++;
    }

    return chosen_idx;
}

/*
 * allocate_memory:
 *  - find a free block per policy
 *  - remove it from freelist
 *  - set its pid and shrink its end to satisfy request
 *  - insert allocated block into alloclist by ascending address
 *  - if leftover fragment exists, create fragment (pid=0) and insert back into freelist
 *    according to policy:
 *      FIFO (policy==1): list_add_to_back()
 *      BEST (policy==2): list_add_ascending_by_blocksize()
 *      WORST (policy==3): list_add_descending_by_blocksize()
 */
void allocate_memory(list_t * freelist, list_t * alloclist, int pid, int blocksize, int policy) {
    if (!freelist) return;

    /* quick check: any free block of sufficient size? */
    if (!list_is_in_by_size(freelist, blocksize)) {
        printf("Error: Memory Allocation %d blocks\n", blocksize);
        return;
    }

    int idx = find_index_for_allocation(freelist, blocksize, policy);
    if (idx < 0) {
        printf("Error: Memory Allocation %d blocks\n", blocksize);
        return;
    }

    /* remove chosen free block */
    block_t *blk = list_remove_at_index(freelist, idx);
    if (!blk) {
        printf("Error: Memory Allocation %d blocks\n", blocksize);
        return;
    }

    /* save original end for fragment creation */
    int original_end = blk->end;

    /* allocate requested portion */
    blk->pid = pid;
    blk->end = blk->start + blocksize - 1;

    /* add allocated block into allocated-list sorted by address */
    list_add_ascending_by_address(alloclist, blk);

    /* if leftover space exists, create a fragment and insert into freelist by policy */
    if (original_end > blk->end) {
        block_t *fragment = (block_t*) malloc(sizeof(block_t));
        if (!fragment) {
            fprintf(stderr, "Error: malloc failed\n");
            exit(1);
        }
        fragment->pid = 0;
        fragment->start = blk->end + 1;
        fragment->end = original_end;

        if (policy == 1) {
            list_add_to_back(freelist, fragment); /* FIFO */
        } else if (policy == 2) {
            list_add_ascending_by_blocksize(freelist, fragment); /* Best Fit */
        } else if (policy == 3) {
            list_add_descending_by_blocksize(freelist, fragment); /* Worst Fit */
        } else {
            list_add_to_back(freelist, fragment);
        }
    }
}

/*
 * deallocate_memory:
 *  - locate block in alloclist by pid
 *  - remove it from alloclist
 *  - set pid to 0
 *  - insert back into freelist according to policy
 * Note: actual coalescing is triggered by -99999 0 (coalese_memory) as per spec.
 */
void deallocate_memory(list_t * alloclist, list_t * freelist, int pid, int policy) {
    if (!alloclist) return;

    /* find index of pid in alloclist */
    int idx = list_get_index_of_by_Pid(alloclist, pid);
    if (idx < 0) {
        printf("Error: Can't locate Memory Used by PID: %d\n", pid);
        return;
    }

    /* remove block from alloclist */
    block_t *blk = list_remove_at_index(alloclist, idx);
    if (!blk) {
        printf("Error: Can't locate Memory Used by PID: %d\n", pid);
        return;
    }

    /* mark as free */
    blk->pid = 0;

    /* insert into freelist per policy */
    if (policy == 1) {
        list_add_to_back(freelist, blk); /* FIFO */
    } else if (policy == 2) {
        list_add_ascending_by_blocksize(freelist, blk); /* Best Fit */
    } else if (policy == 3) {
        list_add_descending_by_blocksize(freelist, blk); /* Worst Fit */
    } else {
        list_add_to_back(freelist, blk);
    }
}

/* Given free list, create sorted list by address and coalesce adjacent free blocks */
list_t* coalese_memory(list_t * list){
    list_t *temp_list = list_alloc();
    block_t *blk;

    while ((blk = list_remove_from_front(list)) != NULL) {  /* sort the list in ascending order by address */
        list_add_ascending_by_address(temp_list, blk);
    }

    /* try to combine physically adjacent blocks */
    list_coalese_nodes(temp_list);

    return temp_list;
}

/* Nicely print a list */
void print_list(list_t * list, char * message){
    node_t *current = list->head;
    block_t *blk;
    int i = 0;

    printf("%s:\n", message);

    while (current != NULL) {
        blk = current->blk;
        printf("Block %d:\t START: %d\t END: %d", i, blk->start, blk->end);

        if (blk->pid != 0)
            printf("\t PID: %d\n", blk->pid);
        else
            printf("\n");

        current = current->next;
        i += 1;
    }
}

/* DO NOT MODIFY */
int main(int argc, char *argv[])
{
    int PARTITION_SIZE, inputdata[200][2], N = 0, Memory_Mgt_Policy;

    list_t *FREE_LIST = list_alloc();   /* list that holds all free blocks (PID is always zero) */
    list_t *ALLOC_LIST = list_alloc();  /* list that holds all allocated blocks */
    int i;

    if (argc != 3) {
        printf("usage: ./mmu <input file> -{F | B | W }  \n(F=FIFO | B=BESTFIT | W-WORSTFIT)\n");
        exit(1);
    }

    get_input(argv, inputdata, &N, &PARTITION_SIZE, &Memory_Mgt_Policy);

    /* Allocate the initial partition of size PARTITION_SIZE */
    block_t * partition = (block_t*) malloc(sizeof(block_t));   /* create the partition metadata */
    if (!partition) {
        fprintf(stderr, "Error: malloc failed\n");
        exit(1);
    }
    partition->start = 0;
    partition->end = PARTITION_SIZE + partition->start - 1;

    list_add_to_front(FREE_LIST, partition);          /* add partition to free list */

    for (i = 0; i < N; i++) { /* loop through all the input data and simulate a memory management policy */
        printf("************************\n");
        if (inputdata[i][0] != -99999 && inputdata[i][0] > 0) {
            printf("ALLOCATE: %d FROM PID: %d\n", inputdata[i][1], inputdata[i][0]);
            allocate_memory(FREE_LIST, ALLOC_LIST, inputdata[i][0], inputdata[i][1], Memory_Mgt_Policy);
        }
        else if (inputdata[i][0] != -99999 && inputdata[i][0] < 0) {
            printf("DEALLOCATE MEM: PID %d\n", abs(inputdata[i][0]));
            deallocate_memory(ALLOC_LIST, FREE_LIST, abs(inputdata[i][0]), Memory_Mgt_Policy);
        }
        else {
            printf("COALESCE/COMPACT\n");
            FREE_LIST = coalese_memory(FREE_LIST);
        }

        printf("************************\n");
        print_list(FREE_LIST, "Free Memory");
        print_list(ALLOC_LIST, "\nAllocated Memory");
        printf("\n\n");
    }

    list_free(FREE_LIST);
    list_free(ALLOC_LIST);

    return 0;
}
