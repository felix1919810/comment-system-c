/*
 * 简易评论系统（C11）
 * 编译：gcc -std=c11 -Wall -Wextra comment_system.c -o comments
 * 运行：./comments（Windows 用 .\comments.exe）
 * 示例：用 1 发表主评论，再用 2 回复 ID 1，选 3 查看评论树。
 * 数据保存在内存中，退出后释放。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <limits.h>
#include <errno.h>
#include <ctype.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define MAX_CONTENT_LEN 512
#define MAX_AUTHOR_LEN 64
#define MAX_DEPTH 3
#define INIT_CHILDREN_CAPACITY 4

typedef struct CommentNode {
    int id, depth, likes;
    char content[MAX_CONTENT_LEN], author[MAX_AUTHOR_LEN];
    time_t timestamp;
    struct CommentNode *parent, **children;
    size_t childCount, childCapacity;
} CommentNode;

typedef struct {
    CommentNode **roots;
    size_t rootCount, rootCapacity;
    int nextId;
} CommentSystem;

// 主评论和子回复共用扩容逻辑，失败时保留原数组。
static int append(CommentNode ***list, size_t *count, size_t *capacity,
                  CommentNode *node) {
    if (*count == *capacity) {
        if (*capacity > (size_t)-1 / sizeof(node) / 2) return 0;
        size_t cap = *capacity ? 2 * *capacity : INIT_CHILDREN_CAPACITY;
        CommentNode **tmp = realloc(*list, cap * sizeof(node));
        if (!tmp) return 0;
        *list = tmp;
        *capacity = cap;
    }
    (*list)[(*count)++] = node;
    return 1;
}

static CommentNode *findById(CommentNode **list, size_t count, int id) {
    for (size_t i = 0; i < count; ++i) {
        CommentNode *p = list[i];
        if (p->id == id) return p;
        CommentNode *hit = findById(p->children, p->childCount, id);
        if (hit) return hit;
    }
    return NULL;
}

static void printNode(const CommentNode *p) {
    char date[32] = "未知时间";
    struct tm *local = localtime(&p->timestamp);
    if (local) strftime(date, sizeof date, "%Y-%m-%d %H:%M:%S", local);
    printf("[ID %d] %s | %s | 赞 %d", p->id, p->author, date, p->likes);
    if (p->parent) printf(" | 回复 #%d", p->parent->id);
    printf("\n%*s%s\n", 4 * p->depth + 2, "", p->content);
}

// 前序遍历。author 为空指针时显示整棵树，否则仅打印匹配项。
static size_t displayComments(CommentNode **list, size_t count, const char *author) {
    size_t hits = 0;
    for (size_t i = 0; i < count; ++i) {
        CommentNode *p = list[i];
        if (!author || strcmp(author, p->author) == 0) {
            printf("%*s%s", 4 * p->depth, "", p->depth ? "|-- " : "");
            printNode(p);
            ++hits;
        }
        hits += displayComments(p->children, p->childCount, author);
    }
    return hits;
}

// 后序释放，同时返回被删除的节点数。
static size_t freeTree(CommentNode *p) {
    size_t n = 1;
    for (size_t i = 0; i < p->childCount; ++i)
        n += freeTree(p->children[i]);
    free(p->children);
    free(p);
    return n;
}

static void deleteComment(CommentSystem *s, CommentNode *p) {
    CommentNode *parent = p->parent;
    CommentNode **list = parent ? parent->children : s->roots;
    size_t *count = parent ? &parent->childCount : &s->rootCount;
    for (size_t i = 0; i < *count; ++i) {
        if (list[i] != p) continue;
        memmove(list + i, list + i + 1, (*count - i - 1) * sizeof(*list));
        list[--(*count)] = NULL;
        printf("已删除 %zu 条评论（含回复）。\n", freeTree(p));
        return;
    }
}

static size_t countComments(CommentNode **list, size_t count) {
    size_t total = count;
    for (size_t i = 0; i < count; ++i)
        total += countComments(list[i]->children, list[i]->childCount);
    return total;
}

static void statistics(const CommentSystem *s) {
    size_t total = countComments(s->roots, s->rootCount);
    size_t replies = total - s->rootCount;
    double avg = s->rootCount ? (double)replies / s->rootCount : 0;
    printf("评论总数：%zu\n主评论数：%zu\n回复数：%zu\n平均回复数：%.2f\n",
           total, s->rootCount, replies, avg);
}

// 逐行读取，丢弃超长行的尾部，避免干扰下一次输入。
static int readLine(const char *prompt, char *buf, int capacity) {
    for (;;) {
        fputs(prompt, stdout);
        fflush(stdout);
        if (!fgets(buf, capacity, stdin)) return 0;
        if (!strchr(buf, '\n')) {
            int c = getchar();
            if (c != '\n' && c != EOF) {
                while (c != '\n' && c != EOF) c = getchar();
                printf("输入过长，最多 %d 字节。\n", capacity - 1);
                continue;
            }
        }
        buf[strcspn(buf, "\r\n")] = '\0';
        if (buf[strspn(buf, " \t")]) return 1;
        puts("输入不能为空。");
    }
}

static int readNumber(const char *prompt) {
    char buf[64], *end;
    while (readLine(prompt, buf, sizeof buf)) {
        errno = 0;
        long value = strtol(buf, &end, 10);
        if (end != buf && !errno && value >= 0 && value <= INT_MAX) {
            while (isspace((unsigned char)*end)) ++end;
            if (!*end) return (int)value;
        }
        puts("请输入有效的非负整数。");
    }
    return -1;
}

static CommentNode *selectComment(CommentSystem *s) {
    int id = readNumber("评论 ID：");
    CommentNode *p = findById(s->roots, s->rootCount, id);
    if (!p && id >= 0) puts("未找到该评论。");
    return p;
}

static void addComment(CommentSystem *s, CommentNode *parent) {
    if (parent && parent->depth >= MAX_DEPTH) {
        puts("已达到最大回复深度 3。");
        return;
    }
    if (s->nextId == INT_MAX) {
        puts("评论 ID 已用完。");
        return;
    }
    CommentNode *p = malloc(sizeof *p);
    if (!p) {
        puts("内存不足。");
        return;
    }
    *p = (CommentNode){.id = s->nextId, .parent = parent,
                       .depth = parent ? parent->depth + 1 : 0};
    if (!readLine("内容：", p->content, MAX_CONTENT_LEN) ||
        !readLine("作者：", p->author, MAX_AUTHOR_LEN)) {
        free(p);
        return;
    }
    p->timestamp = time(NULL);
    int ok = parent
        ? append(&parent->children, &parent->childCount, &parent->childCapacity, p)
        : append(&s->roots, &s->rootCount, &s->rootCapacity, p);
    if (!ok) {
        free(p);
        puts("扩容失败。");
        return;
    }
    ++s->nextId;
    printf("发布成功，ID %d。\n", p->id);
}

static void searchMenu(CommentSystem *s) {
    char author[MAX_AUTHOR_LEN];
    for (;;) {
        int option = readNumber("\n1. 根据ID查找  2. 根据作者查找  0. 返回主菜单\n选择：");
        if (option <= 0) return;
        if (option == 1) {
            CommentNode *p = selectComment(s);
            if (p) printNode(p);
        } else if (option == 2) {
            if (!readLine("作者：", author, sizeof author)) return;
            printf("共找到 %zu 条评论。\n",
                   displayComments(s->roots, s->rootCount, author));
        } else puts("无效选项。");
    }
}

int main(void) {
#ifdef _WIN32
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
#endif
    CommentSystem systemData = {.nextId = 1};
    CommentSystem *s = &systemData;
    for (;;) {
        puts("\n========== 评论系统 ==========\n"
             "1. 添加主评论    2. 添加回复\n"
             "3. 显示所有评论  4. 查找评论\n"
             "5. 删除评论      6. 点赞评论\n"
             "7. 统计信息      0. 退出程序");
        int choice = readNumber("选择：");
        if (choice <= 0) break;
        CommentNode *p;
        switch (choice) {
            case 1:
                addComment(s, NULL);
                break;
            case 2:
                p = selectComment(s);
                if (p) addComment(s, p);
                break;
            case 3:
                if (!displayComments(s->roots, s->rootCount, NULL))
                    puts("暂无评论。");
                break;
            case 4:
                searchMenu(s);
                break;
            case 5:
                p = selectComment(s);
                if (p) deleteComment(s, p);
                break;
            case 6:
                p = selectComment(s);
                if (p && p->likes < INT_MAX) printf("点赞成功，赞 %d。\n", ++p->likes);
                else if (p) puts("点赞数已达上限。");
                break;
            case 7:
                statistics(s);
                break;
            default:
                puts("无效选项。");
        }
    }
    for (size_t i = 0; i < s->rootCount; ++i) freeTree(s->roots[i]);
    free(s->roots);
    return 0;
}
