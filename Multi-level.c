#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>   
#include "cJSON.h"

//constants
#define JSON_FILE        "Assignment -2.json"
#define DAT_FILE         "products.dat"
#define COUNTRY_IDX_FILE "country.idx"
#define CITY_IDX_FILE    "city.idx"
#define PRODUCT_IDX_FILE "product.idx"

#define MAX_STR   128      
#define MAX_ID     32
#define MAX_NAME   64
#define MAX_BRAND  32
#define MAX_CAT    32
#define MAX_CURR    8
#define MAX_WARE   16
#define MAX_ISBN   24
#define MAX_DESC  256
#define MAX_EXTRA  16

#define MAX_COUNTRIES   20
#define MAX_CITIES     200
#define MAX_PRODUCTS  2000

#define RSS_HEAP_SIZE    4   /* heap size used in Replacement Selection Sort */

//struct definitions


//one product record stored in the .dat binary file
typedef struct {
    char  product_id[MAX_ID];
    char  name[MAX_NAME];
    char  brand[MAX_BRAND];
    char  category[MAX_CAT];
    float price;
    char  currency[MAX_CURR];
    int   stock;
    char  warehouse[MAX_WARE];
    char  isbn[MAX_ISBN];
    char  description[MAX_DESC];
    char  extra[MAX_EXTRA];
    char  city[MAX_NAME];
    char  country[MAX_NAME];
} ProductRecord;

//country index entry (physically sorted via RSS)
typedef struct {
    char name[MAX_NAME];
    int  city_offset;     //1-based row in city index pointing to first city (alphabetically) 
} CountryEntry;

//city index entry (insertion order, alphabetical order via next_city chain)
typedef struct {
    char city_name[MAX_NAME];
    char country_name[MAX_NAME];
    int  next_city;       //1-based row of next city in alphabetical order for same country; -1 = end 
    int  product_offset;  //1-based row in product index of first product alphabetically */
} CityEntry;

//product index entry (insertion order; alphabetical order via next_product chain) 
typedef struct {
    char product_name[MAX_NAME];
    char city_name[MAX_NAME];
    int  next_product;    //1-based row of next product alphabetically in same city; -1 = end
    int  dat_offset;      //0-based record number in .dat file
} ProductEntry;

//in-memory index tables
static CountryEntry country_idx[MAX_COUNTRIES];
static int          country_count = 0;

static CityEntry    city_idx[MAX_CITIES];
static int          city_count = 0;

static ProductEntry product_idx[MAX_PRODUCTS];
static int          product_count = 0;

static int          dat_record_count = 0;  //total records written to .dat

//read JSON and write binary .dat file

//temp structures for index building
#define MAX_CITIES_PER_COUNTRY 20
#define MAX_PRODS_PER_CITY     100

typedef struct {
    char city_name[MAX_NAME];
    int  prod_start;   //0-based first product record index in .dat for this city
    int  prod_count;
} TmpCity;

typedef struct {
    char     country_name[MAX_NAME];
    TmpCity  cities[MAX_CITIES_PER_COUNTRY];
    int      city_count;
} TmpCountry;

static TmpCountry tmp_countries[MAX_COUNTRIES];
static int        tmp_country_count = 0;


//safe cJSON string copy helper
static void cj_str(const cJSON *item, char *buf, int buf_size) {
    if (item && cJSON_IsString(item) && item->valuestring)
        strncpy(buf, item->valuestring, buf_size - 1);
    else
        buf[0] = '\0';
    buf[buf_size - 1] = '\0';
}

static void parse_json_and_write_dat(void) {
    //reading JSON
    FILE *f = fopen(JSON_FILE, "r");
    if (!f) {
        fprintf(stderr, "ERROR: Cannot open '%s'. Make sure it is in the same directory.\n", JSON_FILE);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    rewind(f);
    char *src = (char *)malloc(fsize + 1);
    if (!src) { fprintf(stderr, "malloc failed\n"); exit(1); }
    fread(src, 1, fsize, f);
    src[fsize] = '\0';
    fclose(f);

    //parsing with cJSON
    cJSON *root = cJSON_Parse(src);
    free(src);
    if (!root) {
        fprintf(stderr, "ERROR: cJSON_Parse failed: %s\n", cJSON_GetErrorPtr());
        exit(1);
    }
    if (!cJSON_IsArray(root)) {
        fprintf(stderr, "ERROR: Top-level JSON value is not an array.\n");
        cJSON_Delete(root);
        exit(1);
    }

    
    FILE *dat = fopen(DAT_FILE, "wb");
    if (!dat) { perror("fopen products.dat"); cJSON_Delete(root); exit(1); }

    dat_record_count  = 0;
    tmp_country_count = 0;

    //iterating country objects
    cJSON *country_obj = NULL;
    cJSON_ArrayForEach(country_obj, root) {

        if (tmp_country_count >= MAX_COUNTRIES) {
            fprintf(stderr, "MAX_COUNTRIES (%d) exceeded, skipping.\n", MAX_COUNTRIES);
            continue;
        }

        TmpCountry *tc = &tmp_countries[tmp_country_count];
        tc->city_count = 0;

        //country field
        char country_name[MAX_NAME] = "";
        cj_str(cJSON_GetObjectItemCaseSensitive(country_obj, "country"),
               country_name, MAX_NAME);
        strncpy(tc->country_name, country_name, MAX_NAME - 1);

        //cities array
        cJSON *cities_arr = cJSON_GetObjectItemCaseSensitive(country_obj, "cities");
        if (!cJSON_IsArray(cities_arr)) {
            tmp_country_count++;
            continue;
        }

        cJSON *city_obj = NULL;
        cJSON_ArrayForEach(city_obj, cities_arr) {

            if (tc->city_count >= MAX_CITIES_PER_COUNTRY) {
                fprintf(stderr, "MAX_CITIES_PER_COUNTRY exceeded, skipping city.\n");
                continue;
            }

            TmpCity *tcy = &tc->cities[tc->city_count];
            tcy->prod_start = dat_record_count;
            tcy->prod_count = 0;

            //city_name field
            char city_name[MAX_NAME] = "";
            cj_str(cJSON_GetObjectItemCaseSensitive(city_obj, "city_name"),
                   city_name, MAX_NAME);
            strncpy(tcy->city_name, city_name, MAX_NAME - 1);

            //products array
            cJSON *products_arr = cJSON_GetObjectItemCaseSensitive(city_obj, "products");
            if (cJSON_IsArray(products_arr)) {

                cJSON *prod_obj = NULL;
                cJSON_ArrayForEach(prod_obj, products_arr) {

                    ProductRecord rec;
                    memset(&rec, 0, sizeof(rec));

                    //city / country (injected from outer loops)
                    strncpy(rec.city,    city_name,    MAX_NAME - 1);
                    strncpy(rec.country, country_name, MAX_NAME - 1);

                    //product id
                    cj_str(cJSON_GetObjectItemCaseSensitive(prod_obj, "product_id"),
                           rec.product_id, MAX_ID);

                    //product_info
                    cJSON *info = cJSON_GetObjectItemCaseSensitive(prod_obj, "product_info");
                    if (cJSON_IsObject(info)) {
                        cj_str(cJSON_GetObjectItemCaseSensitive(info, "name"),
                               rec.name, MAX_NAME);
                        cj_str(cJSON_GetObjectItemCaseSensitive(info, "brand"),
                               rec.brand, MAX_BRAND);
                        cj_str(cJSON_GetObjectItemCaseSensitive(info, "category"),
                               rec.category, MAX_CAT);
                    }

                    //pricing
                    cJSON *pricing = cJSON_GetObjectItemCaseSensitive(prod_obj, "pricing");
                    if (cJSON_IsObject(pricing)) {
                        cJSON *price_item = cJSON_GetObjectItemCaseSensitive(pricing, "price");
                        if (price_item && cJSON_IsNumber(price_item))
                            rec.price = (float)price_item->valuedouble;

                        cJSON *cur_item = cJSON_GetObjectItemCaseSensitive(pricing, "currency");
                        if (cur_item && cJSON_IsString(cur_item) && cur_item->valuestring)
                            strncpy(rec.currency, cur_item->valuestring, MAX_CURR - 1);
                        else
                            strncpy(rec.currency, "EUR", MAX_CURR - 1);
                    } else {
                        strncpy(rec.currency, "EUR", MAX_CURR - 1);
                    }

                    //inventory
                    cJSON *inv = cJSON_GetObjectItemCaseSensitive(prod_obj, "inventory");
                    if (cJSON_IsObject(inv)) {
                        cJSON *stock_item = cJSON_GetObjectItemCaseSensitive(inv, "stock");
                        if (stock_item && cJSON_IsNumber(stock_item))
                            rec.stock = stock_item->valueint;

                        cJSON *ware_item = cJSON_GetObjectItemCaseSensitive(inv, "warehouse");
                        if (ware_item && cJSON_IsString(ware_item) && ware_item->valuestring)
                            strncpy(rec.warehouse, ware_item->valuestring, MAX_WARE - 1);
                    }

                    //isbn (may be null) 
                    cJSON *isbn_item = cJSON_GetObjectItemCaseSensitive(prod_obj, "isbn");
                    if (isbn_item && cJSON_IsString(isbn_item) && isbn_item->valuestring)
                        strncpy(rec.isbn, isbn_item->valuestring, MAX_ISBN - 1);

                    //description 
                    cj_str(cJSON_GetObjectItemCaseSensitive(prod_obj, "description"),
                           rec.description, MAX_DESC);

                    //extra (may be null) 
                    cJSON *extra_item = cJSON_GetObjectItemCaseSensitive(prod_obj, "extra");
                    if (extra_item && cJSON_IsString(extra_item) && extra_item->valuestring)
                        strncpy(rec.extra, extra_item->valuestring, MAX_EXTRA - 1);

                    //write record to .dat
                    fwrite(&rec, sizeof(ProductRecord), 1, dat);
                    dat_record_count++;
                    tcy->prod_count++;
                }
            }

            tc->city_count++;
        }

        tmp_country_count++;
    }

    fclose(dat);
    cJSON_Delete(root);

    printf("Parsed '%s' -> wrote %d records to '%s'.\n",
           JSON_FILE, dat_record_count, DAT_FILE);
    printf("Found %d countries.\n", tmp_country_count);
}



//Replacement Selection Sort: sorts strings array in-place, ascending

typedef struct {
    char val[MAX_NAME];
    int  active;
} RssNode;

static void rss_sift_down(RssNode *heap, int n, int i) {
    while (1) {
        int s = i, l = 2*i+1, r = 2*i+2;
        if (l < n && heap[l].active && strcasecmp(heap[l].val, heap[s].val) < 0) s = l;
        if (r < n && heap[r].active && strcasecmp(heap[r].val, heap[s].val) < 0) s = r;
        if (s == i) break;
        RssNode tmp = heap[i]; heap[i] = heap[s]; heap[s] = tmp;
        i = s;
    }
}

static void replacement_selection_sort(char names[][MAX_NAME], int n, int verbose) {
    if (n <= 0) return;

    //output buffer 
    char *out = (char *)malloc(n * MAX_NAME);
    if (!out) { fprintf(stderr, "malloc failed\n"); exit(1); }
    int out_cnt = 0;

    
    RssNode heap[RSS_HEAP_SIZE];
    int heap_sz = 0;

    //deferred (next-run) buffer — at most n elements
    char (*def)[MAX_NAME] = malloc(n * MAX_NAME);
    if (!def) { fprintf(stderr, "malloc failed\n"); exit(1); }
    int def_cnt = 0;

    int inp = 0; //next input index 

    //fill heap initially 
    while (inp < n && heap_sz < RSS_HEAP_SIZE) {
        strncpy(heap[heap_sz].val, names[inp++], MAX_NAME-1);
        heap[heap_sz].val[MAX_NAME-1] = '\0';
        heap[heap_sz].active = 1;
        heap_sz++;
    }
    //build min-heap 
    for (int i = heap_sz/2 - 1; i >= 0; i--)
        rss_sift_down(heap, heap_sz, i);

    int run = 1;
    char last[MAX_NAME] = "";

    if (verbose) {
        printf("\n  +--------------------------------------------------+\n");
        printf("  |    Replacement Selection Sort  (heap size = %d)   |\n", RSS_HEAP_SIZE);
        printf("  +--------------------------------------------------+\n");
        printf("  Input sequence: ");
        for (int i = 0; i < n; i++) printf("[%s]%s", names[i], i<n-1?", ":"");
        printf("\n\n  --- Run %d ---\n", run);
    }

    while (out_cnt < n) {
        //find min active node 
        int mi = -1;
        for (int i = 0; i < heap_sz; i++)
            if (heap[i].active && (mi < 0 || strcasecmp(heap[i].val, heap[mi].val) < 0))
                mi = i;

        if (mi < 0) {
            //heap exhausted -> start new run from deferred 
            if (verbose && def_cnt > 0) {
                printf("  --- End of Run %d ---\n", run);
                run++;
                printf("  --- Run %d ---\n", run);
            }
            heap_sz = 0;
            int fill = (def_cnt < RSS_HEAP_SIZE) ? def_cnt : RSS_HEAP_SIZE;
            for (int i = 0; i < fill; i++) {
                strncpy(heap[i].val, def[i], MAX_NAME-1);
                heap[i].val[MAX_NAME-1] = '\0';
                heap[i].active = 1;
                heap_sz++;
            }
            int rem = def_cnt - fill;
            for (int i = 0; i < rem; i++) strncpy(def[i], def[i+fill], MAX_NAME);
            def_cnt = rem;
            last[0] = '\0';
            for (int i = heap_sz/2 - 1; i >= 0; i--)
                rss_sift_down(heap, heap_sz, i);
            continue;
        }

        //output minimum 
        strncpy(out + out_cnt * MAX_NAME, heap[mi].val, MAX_NAME);
        if (verbose)
            printf("    Output[%2d]: %-30s (from heap[%d])\n", out_cnt+1, heap[mi].val, mi);
        strncpy(last, heap[mi].val, MAX_NAME-1);
        out_cnt++;

        //refill heap slot 
        if (inp < n) {
            char nxt[MAX_NAME];
            strncpy(nxt, names[inp++], MAX_NAME-1);
            nxt[MAX_NAME-1] = '\0';
            if (strcasecmp(nxt, last) >= 0) {
                //same run 
                strncpy(heap[mi].val, nxt, MAX_NAME-1);
                heap[mi].val[MAX_NAME-1] = '\0';
                heap[mi].active = 1;
            } else {
                //defer to next run 
                strncpy(def[def_cnt], nxt, MAX_NAME-1);
                def[def_cnt][MAX_NAME-1] = '\0';
                def_cnt++;
                heap[mi].active = 0;
            }
        } else {
            heap[mi].active = 0;
        }
    }
    if (verbose) {
        printf("  --- End of Run %d ---\n\n", run);
        printf("  Sorted output: ");
        for (int i = 0; i < n; i++) printf("[%s]%s", out + i*MAX_NAME, i<n-1?", ":"");
        printf("\n");
        printf("  +--------------------------------------------------+\n\n");
    }

    //copy sorted result back 
    for (int i = 0; i < n; i++)
        strncpy(names[i], out + i*MAX_NAME, MAX_NAME);

    free(out);
    free(def);
}


//building three-level index tables

//link cities alphabetically via next_city pointers, returns first row(1-based)

static int build_linked_chain_cities(int *row_ids, char names[][MAX_NAME], int count) {
    if (count == 0) return -1;
    //Sort a copy
    char sorted[MAX_CITIES_PER_COUNTRY][MAX_NAME];
    for (int i = 0; i < count; i++) strncpy(sorted[i], names[i], MAX_NAME-1);
    replacement_selection_sort(sorted, count, 0);

    //for each sorted position, find the matching row_id 
    //use a "used" flag to handle duplicate names (none in this dataset, but safe) 
    int used[MAX_CITIES_PER_COUNTRY];
    memset(used, 0, sizeof(used));

    int first_row = -1;
    int prev_row  = -1;

    for (int si = 0; si < count; si++) {
        int found = -1;
        for (int k = 0; k < count; k++) {
            if (!used[k] && strcasecmp(names[k], sorted[si]) == 0) {
                found = k;
                used[k] = 1;
                break;
            }
        }
        if (found < 0) continue;
        int row = row_ids[found];  //0-based index into city_idx 
        if (si == 0) first_row = row + 1; //convert to 1-based 
        if (prev_row >= 0)
            city_idx[prev_row].next_city = row + 1; //1-based 
        prev_row = row;
    }
    if (prev_row >= 0) city_idx[prev_row].next_city = -1;
    return first_row; //1-based
}

static int build_linked_chain_products(int *row_ids, char names[][MAX_NAME], int count) {
    if (count == 0) return -1;
    char sorted[MAX_PRODS_PER_CITY][MAX_NAME];
    for (int i = 0; i < count; i++) strncpy(sorted[i], names[i], MAX_NAME-1);
    replacement_selection_sort(sorted, count, 0);

    int used[MAX_PRODS_PER_CITY];
    memset(used, 0, sizeof(used));

    int first_row = -1;
    int prev_row  = -1;

    for (int si = 0; si < count; si++) {
        int found = -1;
        for (int k = 0; k < count; k++) {
            if (!used[k] && strcasecmp(names[k], sorted[si]) == 0) {
                found = k;
                used[k] = 1;
                break;
            }
        }
        if (found < 0) continue;
        int row = row_ids[found]; //0-based index into product_idx 
        if (si == 0) first_row = row + 1;
        if (prev_row >= 0)
            product_idx[prev_row].next_product = row + 1;
        prev_row = row;
    }
    if (prev_row >= 0) product_idx[prev_row].next_product = -1;
    return first_row;
}

static void build_indexes(void) {
    country_count = 0;
    city_count    = 0;
    product_count = 0;

    //Step A: Collect country names and RSS-sort them
    char country_names[MAX_COUNTRIES][MAX_NAME];
    for (int i = 0; i < tmp_country_count; i++)
        strncpy(country_names[i], tmp_countries[i].country_name, MAX_NAME-1);

    replacement_selection_sort(country_names, tmp_country_count, 0);

    //Step B: For each sorted country, process its cities
    for (int sci = 0; sci < tmp_country_count; sci++) {
        //find original index in tmp_countries[] for this sorted country
        int orig = -1;
        for (int i = 0; i < tmp_country_count; i++)
            if (strcmp(tmp_countries[i].country_name, country_names[sci]) == 0) { orig = i; break; }
        if (orig < 0) continue;

        TmpCountry *tc = &tmp_countries[orig];
        int n_cities = tc->city_count;

        //city row indices (0-based in city_idx) and names for this country
        int  city_rows[MAX_CITIES_PER_COUNTRY];
        char city_names[MAX_CITIES_PER_COUNTRY][MAX_NAME];

        for (int ci = 0; ci < n_cities; ci++) {
            TmpCity *tcy = &tc->cities[ci];

            //add city entry to city_idx (insertion order) 
            if (city_count >= MAX_CITIES) {
                fprintf(stderr, "MAX_CITIES (%d) exceeded.\n", MAX_CITIES);
                break;
            }
            CityEntry *ce = &city_idx[city_count];
            memset(ce, 0, sizeof(*ce));
            strncpy(ce->city_name,    tcy->city_name,    MAX_NAME-1);
            strncpy(ce->country_name, tc->country_name,  MAX_NAME-1);
            ce->next_city     = -1;
            ce->product_offset = -1;

            city_rows[ci]  = city_count;
            strncpy(city_names[ci], tcy->city_name, MAX_NAME-1);

            //Step C: For each city, process its products
            int n_prods = tcy->prod_count;
            int  prod_rows[MAX_PRODS_PER_CITY];
            char prod_names[MAX_PRODS_PER_CITY][MAX_NAME];

            //we need to read the product names from the .dat file to build the index
            FILE *dat = fopen(DAT_FILE, "rb");
            if (!dat) { perror("fopen dat"); exit(1); }

            for (int pi = 0; pi < n_prods; pi++) {
                int dat_rec = tcy->prod_start + pi;  //0-based .dat record
                fseek(dat, (long)dat_rec * sizeof(ProductRecord), SEEK_SET);
                ProductRecord rec;
                fread(&rec, sizeof(ProductRecord), 1, dat);

                if (product_count >= MAX_PRODUCTS) {
                    fprintf(stderr, "MAX_PRODUCTS (%d) exceeded.\n", MAX_PRODUCTS);
                    break;
                }
                ProductEntry *pe = &product_idx[product_count];
                memset(pe, 0, sizeof(*pe));
                strncpy(pe->product_name, rec.name,          MAX_NAME-1);
                strncpy(pe->city_name,    tcy->city_name,    MAX_NAME-1);
                pe->next_product = -1;
                pe->dat_offset   = dat_rec;

                prod_rows[pi]  = product_count;
                strncpy(prod_names[pi], rec.name, MAX_NAME-1);
                product_count++;
            }
            fclose(dat);

            //build alphabetical linked list for products in this city
            ce->product_offset = build_linked_chain_products(prod_rows, prod_names, n_prods);

            city_count++;
        }

        //build alphabetical linked list for cities in this country
        int first_city = build_linked_chain_cities(city_rows, city_names, n_cities);

        //add country entry to country_idx 
        CountryEntry *cte = &country_idx[country_count];
        strncpy(cte->name, tc->country_name, MAX_NAME-1);
        cte->city_offset = first_city;
        country_count++;
    }

    printf("Index built: %d countries, %d cities, %d product entries.\n",
           country_count, city_count, product_count);
}


//save and load index files
static void save_indexes(void) {
    FILE *fp;
    fp = fopen(COUNTRY_IDX_FILE, "wb");
    fwrite(&country_count, sizeof(int), 1, fp);
    fwrite(country_idx, sizeof(CountryEntry), country_count, fp);
    fclose(fp);

    fp = fopen(CITY_IDX_FILE, "wb");
    fwrite(&city_count, sizeof(int), 1, fp);
    fwrite(city_idx, sizeof(CityEntry), city_count, fp);
    fclose(fp);

    fp = fopen(PRODUCT_IDX_FILE, "wb");
    fwrite(&product_count, sizeof(int), 1, fp);
    fwrite(product_idx, sizeof(ProductEntry), product_count, fp);
    fclose(fp);
}

static void load_indexes(void) {
    FILE *fp;

    fp = fopen(COUNTRY_IDX_FILE, "rb");
    if (!fp) return;
    fread(&country_count, sizeof(int), 1, fp);
    fread(country_idx, sizeof(CountryEntry), country_count, fp);
    fclose(fp);

    fp = fopen(CITY_IDX_FILE, "rb");
    if (!fp) return;
    fread(&city_count, sizeof(int), 1, fp);
    fread(city_idx, sizeof(CityEntry), city_count, fp);
    fclose(fp);

    fp = fopen(PRODUCT_IDX_FILE, "rb");
    if (!fp) return;
    fread(&product_count, sizeof(int), 1, fp);
    fread(product_idx, sizeof(ProductEntry), product_count, fp);
    fclose(fp);
}

//.dat record access
static int read_dat_record(int rec_idx, ProductRecord *out) {
    FILE *fp = fopen(DAT_FILE, "rb");
    if (!fp) { perror("fopen dat"); return 0; }
    fseek(fp, (long)rec_idx * sizeof(ProductRecord), SEEK_SET);
    int r = (int)fread(out, sizeof(ProductRecord), 1, fp);
    fclose(fp);
    return r;
}

static void print_record(const ProductRecord *r, int rec_idx) {
    printf("    [.dat #%d] ID:%-16s | %-22s | %-8s | %-12s | "
           "Price:%7.2f %s | Stock:%3d | City: %s\n",
           rec_idx + 1,
           r->product_id, r->name, r->brand, r->category,
           r->price, r->currency, r->stock, r->city);
}



//index lookup helpers
static int find_country(const char *name) {
    for (int i = 0; i < country_count; i++)
        if (strcmp(country_idx[i].name, name) == 0) return i;
    for (int i = 0; i < country_count; i++)
        if (strcasecmp(country_idx[i].name, name) == 0) return i;
    return -1;
}

//linear search on city_idx
//country_name may be NULL or empty to search across all countries
static int find_city(const char *city_name, const char *country_name) {
    /* First pass: exact country + city match */
    if (country_name && strlen(country_name) > 0) {
        for (int i = 0; i < city_count; i++)
            if (strcasecmp(city_idx[i].city_name,    city_name)    == 0 &&
                strcasecmp(city_idx[i].country_name, country_name) == 0)
                return i;
    }
    //fallback: city name only 
    for (int i = 0; i < city_count; i++)
        if (strcasecmp(city_idx[i].city_name, city_name) == 0) return i;
    return -1;
}


static void display_country_index(void) {
    printf("\n+-------+--------------------------------+-------------+\n");
    printf("| Row # |  Country Name                  | City Offset |\n");
    printf("+-------+--------------------------------+-------------+\n");
    for (int i = 0; i < country_count; i++)
        printf("| [%3d] | %-30s | %11d |\n",
               i + 1, country_idx[i].name, country_idx[i].city_offset);
    printf("+-------+--------------------------------+-------------+\n\n");
}


static void display_city_index(void) {
    printf("\n+-------+----------------------+----------------------+------------+-----------------+\n");
    printf("| Row # | City                 | Country              | Next City  | Product Offset  |\n");
    printf("+-------+----------------------+----------------------+------------+-----------------+\n");
    //traverse country by country using the pointer chain (alphabetical order)
    for (int ci = 0; ci < country_count; ci++) {
        int ptr = country_idx[ci].city_offset; /* 1-based */
        while (ptr != -1) {
            CityEntry *ce = &city_idx[ptr - 1];
            printf("| [%3d] | %-20s | %-20s | %10d | %15d |\n",
                   ptr, ce->city_name, ce->country_name,
                   ce->next_city, ce->product_offset);
            ptr = ce->next_city;
        }
    }
    printf("+-------+----------------------+----------------------+------------+-----------------+\n\n");
}



static void display_product_index(void) {
    printf("\n+--------+--------------------------------+----------------------+------------------+------------+\n");
    printf("| Row #  | Product Name                   | City                 | Next Product Ptr | .dat Rec # |\n");
    printf("+--------+--------------------------------+----------------------+------------------+------------+\n");
    //traverse city chain for each country, product chain for each city 
    for (int ci = 0; ci < country_count; ci++) {
        int cptr = country_idx[ci].city_offset;
        while (cptr != -1) {
            CityEntry *ce = &city_idx[cptr - 1];
            int pptr = ce->product_offset;
            while (pptr != -1) {
                ProductEntry *pe = &product_idx[pptr - 1];
                printf("| [%4d] | %-30s | %-20s | %16d | %10d |\n",
                       pptr, pe->product_name, pe->city_name,
                       pe->next_product, pe->dat_offset + 1);
                pptr = pe->next_product;
            }
            cptr = ce->next_city;
        }
    }
    printf("+--------+--------------------------------+----------------------+------------------+------------+\n\n");
}


//full traversal trace for a given country
static void task4_trace(void) {
    char query_buf[MAX_NAME];
    printf("  Enter country name for full traversal trace\n");
    printf("  (press Enter for default: Turkiye): ");
    fgets(query_buf, MAX_NAME, stdin);
    query_buf[strcspn(query_buf, "\n")] = '\0';
    if (strlen(query_buf) == 0) strncpy(query_buf, "T\xc3\xbcrkiye", MAX_NAME-1);
    const char *query = query_buf;
    printf("\n");
    printf("=================================================================\n");
    printf("  TASK 4  |  Query: All products in \"%s\"\n", query);
    printf("           |  Alphabetically: by city, then by product name\n");
    printf("=================================================================\n\n");

    //Step 1: Country Index lookup 
    int ci = find_country(query);
    if (ci < 0) {
        printf("  [!] Country \"%s\" not found in index.\n\n", query);
        return;
    }
    printf("STEP 1  -> Country Index\n");
    printf("  Accessed row [%d]: \"%s\"  city_offset = %d\n\n",
           ci + 1, country_idx[ci].name, country_idx[ci].city_offset);

    int city_ptr = country_idx[ci].city_offset;
    int city_step = 2;

    while (city_ptr != -1) {
        CityEntry *ce = &city_idx[city_ptr - 1];
        printf("STEP %d  -> City Index  row [%d]: \"%s\"\n",
               city_step, city_ptr, ce->city_name);
        printf("  next_city = %d  |  product_offset = %d\n", ce->next_city, ce->product_offset);

        int prod_ptr = ce->product_offset;
        int prod_step = 1;
        while (prod_ptr != -1) {
            ProductEntry *pe = &product_idx[prod_ptr - 1];
            ProductRecord rec;
            read_dat_record(pe->dat_offset, &rec);
            printf("  STEP %d.%d -> Product Index row [%d]: \"%s\"  next=%d  -> .dat rec #%d\n",
                   city_step, prod_step, prod_ptr,
                   pe->product_name, pe->next_product, pe->dat_offset + 1);
            printf("           Retrieved: ID=%-16s  Price=%7.2f %s  Stock=%3d\n",
                   rec.product_id, rec.price, rec.currency, rec.stock);
            prod_ptr = pe->next_product;
            prod_step++;
        }
        printf("\n");
        city_ptr = ce->next_city;
        city_step++;
    }
    printf("Traversal complete. Total cities: %d  (no .dat scan performed)\n\n", city_step - 2);
}


//insert a new product and relink index pointers
static void insert_product(const char *city_name, const char *prod_name,
                            const char *brand,     const char *category,
                            float price,           const char *currency,
                            int stock) {
    printf("\n=== INSERT: \"%s\" into city \"%s\" ===\n\n", prod_name, city_name);

    //1. Find city 
    int city_row = find_city(city_name, NULL);
    if (city_row < 0) {
        printf("  Error : City \"%s\" not found.\n\n", city_name);
        return;
    }

    //2. Append record to .dat 
    FILE *dat = fopen(DAT_FILE, "ab");
    if (!dat) { perror("fopen dat"); return; }
    ProductRecord rec;
    memset(&rec, 0, sizeof(rec));
    snprintf(rec.product_id, MAX_ID, "NEW-%04d", dat_record_count);
    strncpy(rec.name,     prod_name, MAX_NAME-1);
    strncpy(rec.brand,    brand,     MAX_BRAND-1);
    strncpy(rec.category, category,  MAX_CAT-1);
    rec.price = price;
    strncpy(rec.currency, currency,  MAX_CURR-1);
    rec.stock = stock;
    strncpy(rec.city,    city_idx[city_row].city_name,    MAX_NAME-1);
    strncpy(rec.country, city_idx[city_row].country_name, MAX_NAME-1);
    fwrite(&rec, sizeof(ProductRecord), 1, dat);
    fclose(dat);

    int new_dat_offset = dat_record_count;
    dat_record_count++;

    printf("  Step 1 -> Appended to .dat file at record #%d\n", new_dat_offset + 1);

    //3. Append to product_idx (physically at the end) 
    if (product_count >= MAX_PRODUCTS) { printf("  Error:  Product index full.\n"); return; }
    ProductEntry *new_pe = &product_idx[product_count];
    memset(new_pe, 0, sizeof(*new_pe));
    strncpy(new_pe->product_name, prod_name,  MAX_NAME-1);
    strncpy(new_pe->city_name,    city_name,  MAX_NAME-1);
    new_pe->next_product = -1;
    new_pe->dat_offset   = new_dat_offset;
    int new_row = product_count; // 0-based 
    product_count++;

    printf("  Step 2 -> Product Index: physically appended at row [%d]\n", new_row + 1);

    //4. Re-link alphabetical chain for this city 
    CityEntry *ce = &city_idx[city_row];
    int head = ce->product_offset; // 1-based, or -1 

    if (head == -1) {
        //first product in this city 
        ce->product_offset = new_row + 1;
        printf("  Step 3 -> City \"%s\" product_offset: -1 -> %d  (first product)\n\n",
               city_name, new_row + 1);
    } else if (strcasecmp(prod_name, product_idx[head - 1].product_name) < 0) {
        //new product is alphabetically before the current head 
        new_pe->next_product = head;
        ce->product_offset   = new_row + 1;
        printf("  Step 3 -> New product goes BEFORE \"%s\"\n",
               product_idx[head - 1].product_name);
        printf("            City \"%s\" product_offset: %d -> %d\n",
               city_name, head, new_row + 1);
        printf("            product_idx[%d].next_product = %d\n\n", new_row + 1, head);
    } else {
        //find correct insertion point in the chain 
        int prev = head - 1; //0-based 
        int curr = product_idx[prev].next_product; //1-based or -1 
        while (curr != -1) {
            if (strcasecmp(prod_name, product_idx[curr - 1].product_name) < 0) break;
            prev = curr - 1;
            curr = product_idx[prev].next_product;
        }
        int old_next = product_idx[prev].next_product;
        product_idx[prev].next_product = new_row + 1;
        new_pe->next_product           = curr;

        printf("  Step 3 -> Insert AFTER row [%d] \"%s\", BEFORE %s\n",
               prev + 1, product_idx[prev].product_name,
               curr == -1 ? "end-of-list" : product_idx[curr - 1].product_name);
        printf("            product_idx[%d].next_product: %d -> %d\n",
               prev + 1, old_next, new_row + 1);
        printf("            product_idx[%d].next_product = %d\n\n",
               new_row + 1, curr);
    }

    //5. Save updated indexes 
    save_indexes();

    //6. Show updated chain for this city 
    printf("  Updated product chain for \"%s\":\n", city_name);
    printf("  +--------+--------------------------------+------------------+------------+\n");
    printf("  | Row #  | Product Name                   | Next Product Ptr | .dat Rec # |\n");
    printf("  +--------+--------------------------------+------------------+------------+\n");
    int ptr = ce->product_offset;
    while (ptr != -1) {
        ProductEntry *pe = &product_idx[ptr - 1];
        printf("  | [%4d] | %-30s | %16d | %10d |\n",
               ptr, pe->product_name, pe->next_product, pe->dat_offset + 1);
        ptr = pe->next_product;
    }
    printf("  +--------+--------------------------------+------------------+------------+\n\n");
    printf("   \"%s\" inserted into \"%s\" successfully.\n\n", prod_name, city_name);
}


//search functions (index only)
static void search_by_country(const char *name) {
    printf("\n=== Search by Country: \"%s\" ===\n\n", name);
    int ci = find_country(name);
    if (ci < 0) { printf("  Country not found.\n\n"); return; }

    printf("  Country Index row [%d]: \"%s\"  ->  city_offset = %d\n\n",
           ci + 1, country_idx[ci].name, country_idx[ci].city_offset);

    int city_ptr = country_idx[ci].city_offset;
    while (city_ptr != -1) {
        CityEntry *ce = &city_idx[city_ptr - 1];
        printf("  City [%d]: \"%s\"  (next_city=%d, product_offset=%d)\n",
               city_ptr, ce->city_name, ce->next_city, ce->product_offset);
        int prod_ptr = ce->product_offset;
        while (prod_ptr != -1) {
            ProductEntry *pe = &product_idx[prod_ptr - 1];
            ProductRecord rec;
            read_dat_record(pe->dat_offset, &rec);
            printf("    Product [%d]: \"%s\"  next=%d  -> .dat rec #%d\n",
                   prod_ptr, pe->product_name, pe->next_product, pe->dat_offset + 1);
            print_record(&rec, pe->dat_offset);
            prod_ptr = pe->next_product;
        }
        city_ptr = ce->next_city;
    }
    printf("\n");
}

static void search_by_city(const char *name) {
    printf("\n=== Search by City: \"%s\" ===\n\n", name);
    int row = find_city(name, NULL);
    if (row < 0) { printf("  City not found.\n\n"); return; }

    CityEntry *ce = &city_idx[row];
    printf("  City Index row [%d]: \"%s\" | Country: \"%s\" | product_offset = %d\n\n",
           row + 1, ce->city_name, ce->country_name, ce->product_offset);

    int ptr = ce->product_offset;
    while (ptr != -1) {
        ProductEntry *pe = &product_idx[ptr - 1];
        ProductRecord rec;
        read_dat_record(pe->dat_offset, &rec);
        printf("  Product [%d]: \"%s\"  next=%d  -> .dat rec #%d\n",
               ptr, pe->product_name, pe->next_product, pe->dat_offset + 1);
        print_record(&rec, pe->dat_offset);
        ptr = pe->next_product;
    }
    printf("\n");
}

static void search_by_product(const char *name) {
    printf("\n=== Search by Product: \"%s\" ===\n\n", name);
    int found = 0;
    //traverse index chains — no direct .dat scan 
    for (int ci = 0; ci < country_count; ci++) {
        int cptr = country_idx[ci].city_offset;
        while (cptr != -1) {
            CityEntry *ce = &city_idx[cptr - 1];
            int pptr = ce->product_offset;
            while (pptr != -1) {
                ProductEntry *pe = &product_idx[pptr - 1];
                if (strcasecmp(pe->product_name, name) == 0) {
                    ProductRecord rec;
                    read_dat_record(pe->dat_offset, &rec);
                    printf("  [%d] City: %-16s Country: %-16s -> .dat rec #%d\n",
                           pptr, pe->city_name, rec.country, pe->dat_offset + 1);
                    print_record(&rec, pe->dat_offset);
                    found++;
                }
                pptr = pe->next_product;
            }
            cptr = ce->next_city;
        }
    }
    if (!found) printf("  Product \"%s\" not found.\n", name);
    printf("\n");
}



//console menu
static void flush_stdin(void) {
    int c;
    while ((c = getchar()) != '\n' && c != EOF);
}

static void menu_search(void) {
    printf("\n--- Search ---\n");
    printf("  1. By Country\n");
    printf("  2. By City\n");
    printf("  3. By Product Name\n");
    printf("  0. Back\n");
    printf("  Choice: ");
    int ch = 0;
    if (scanf("%d", &ch) != 1) { flush_stdin(); return; }
    flush_stdin();

    char buf[MAX_NAME];
    switch (ch) {
        case 1:
            printf("  Enter country name: ");
            fgets(buf, MAX_NAME, stdin);
            buf[strcspn(buf, "\n")] = '\0';
            search_by_country(buf);
            break;
        case 2:
            printf("  Enter city name: ");
            fgets(buf, MAX_NAME, stdin);
            buf[strcspn(buf, "\n")] = '\0';
            search_by_city(buf);
            break;
        case 3:
            printf("  Enter product name: ");
            fgets(buf, MAX_NAME, stdin);
            buf[strcspn(buf, "\n")] = '\0';
            search_by_product(buf);
            break;
        case 0: break;
        default: printf("  Invalid option.\n"); break;
    }
}

static void menu_display(void) {
    printf("\n--- Display Index Level ---\n");
    printf("  1. Country Index\n");
    printf("  2. City Index\n");
    printf("  3. Product Index\n");
    printf("  0. Back\n");
    printf("  Choice: ");
    int ch = 0;
    if (scanf("%d", &ch) != 1) { flush_stdin(); return; }
    flush_stdin();
    switch (ch) {
        case 1: display_country_index(); break;
        case 2: display_city_index();    break;
        case 3: display_product_index(); break;
        case 0: break;
        default: printf("  Invalid option.\n"); break;
    }
}

static void menu_insert(void) {
    char city[MAX_NAME], name[MAX_NAME], brand[MAX_BRAND], cat[MAX_CAT], cur[MAX_CURR];
    float price;
    int stock;

    printf("\n--- Insert New Product ---\n");
    printf("  City name     : "); fgets(city,  MAX_NAME,  stdin); city[strcspn(city,  "\n")] = '\0';
    printf("  Product name  : "); fgets(name,  MAX_NAME,  stdin); name[strcspn(name,  "\n")] = '\0';
    printf("  Brand         : "); fgets(brand, MAX_BRAND, stdin); brand[strcspn(brand,"\n")] = '\0';
    printf("  Category      : "); fgets(cat,   MAX_CAT,   stdin); cat[strcspn(cat,   "\n")] = '\0';
    printf("  Price         : "); scanf("%f", &price);  flush_stdin();
    printf("  Currency      : "); fgets(cur,   MAX_CURR,  stdin); cur[strcspn(cur,   "\n")] = '\0';
    if (strlen(cur) == 0) strncpy(cur, "EUR", MAX_CURR-1);
    printf("  Stock         : "); scanf("%d", &stock);  flush_stdin();

    insert_product(city, name, brand, cat, price, cur, stock);
}

static void menu_rss_demo(void) {
    printf("\n--- Apply Replacement Selection Sort ---\n");
    printf("  1. Country Index\n");
    printf("  2. City Index (all cities, insertion order)\n");
    printf("  3. Product Index (all product names, insertion order)\n");
    printf("  0. Back\n");
    printf("  Choice: ");
    int ch = 0;
    if (scanf("%d", &ch) != 1) { flush_stdin(); return; }
    flush_stdin();

    if (ch == 1) {
        printf("\n  [RSS on Country Index — input order from JSON]\n");
        char names[MAX_COUNTRIES][MAX_NAME];
        int n = tmp_country_count;
        for (int i = 0; i < n; i++)
            strncpy(names[i], tmp_countries[i].country_name, MAX_NAME-1);
        replacement_selection_sort(names, n, 1);

    } else if (ch == 2) {
        printf("\n  [RSS on City Index — all cities in insertion order]\n");
        //collect cities in the order they appear in city_idx (insertion order) 
        char names[MAX_CITIES][MAX_NAME];
        int n = city_count;
        for (int i = 0; i < n && i < MAX_CITIES; i++)
            strncpy(names[i], city_idx[i].city_name, MAX_NAME-1);
        replacement_selection_sort(names, n, 1);

    } else if (ch == 3) {
    printf("\n  [RSS on Product Index — all product names in insertion order]\n");
    char names[MAX_PRODUCTS][MAX_NAME];
    int n = product_count;
    for (int i = 0; i < n && i < MAX_PRODUCTS; i++)
        strncpy(names[i], product_idx[i].product_name, MAX_NAME-1);
    replacement_selection_sort(names, n, 1);
}
}



int main(void) {
    

    printf("Multi-Level Secondary Indexing  \n");
    

    //parse JSON, build indexes, save index files
    printf("[STEP 1] Reading JSON and writing binary .dat file...\n");
    parse_json_and_write_dat();

    printf("[STEP 2] Building three-level index hierarchy...\n");
    build_indexes();
    save_indexes();
    load_indexes(); //reload from saved files 
    printf("   Index files saved and verified.\n\n");

    //menu loop
    int running = 1;
    while (running) {
        printf("============================================================\n");
        printf("  MAIN MENU\n");
        printf("------------------------------------------------------------\n");
        printf("  1. Search (Country / City / Product)\n");
        printf("  2. Sort and Display Index Level\n");
        printf("  3. Insert a New Product\n");
        printf("  4. Apply Replacement Selection Sort (Country / City / Product)\n");
        printf("  5. Task 4 Traversal Trace (Turkiye)\n");
        printf("  0. Exit\n");
        printf("------------------------------------------------------------\n");
        printf("  Choice: ");

        int choice = -1;
        if (scanf("%d", &choice) != 1) { flush_stdin(); continue; }
        flush_stdin();

        switch (choice) {
            case 1: menu_search();   break;
            case 2: menu_display();  break;
            case 3: menu_insert();   break;
            case 4: menu_rss_demo(); break;
            case 5: task4_trace();   break;
            case 0:
                printf("\n All file handles closed.\n\n");
                running = 0;
                break;
            default:
                printf("  Invalid option. Please enter 0-5.\n\n");
                break;
        }
    }
    return 0;
}
