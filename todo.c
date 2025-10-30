// todo.c
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "sqlite3.h" // make sure header is in include path

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
// #pragma comment(lib, "sqlite3.lib") // Uncomment if you have sqlite3.lib

#define MAX_TASKS 100
#define ID_ADD 1
#define ID_DELETE 2
#define ID_CLEAR 3

typedef struct
{
    int id;
    char task[256];
    int completed;
} Task;

Task tasks[MAX_TASKS];
int taskCount = 0;

HWND hTaskInput, hTaskList;
sqlite3 *db = NULL;
const char *DB_FILENAME = "tasks.db";

/* ---------- DATABASE FUNCTIONS ---------- */

int InitDB()
{
    int rc = sqlite3_open(DB_FILENAME, &db);
    if (rc != SQLITE_OK)
    {
        char buf[256];
        sprintf(buf, "Cannot open DB: %s", sqlite3_errmsg(db));
        MessageBox(NULL, buf, "DB Error", MB_OK | MB_ICONERROR);
        return rc;
    }

    const char *sql_create =
        "CREATE TABLE IF NOT EXISTS tasks ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "task TEXT NOT NULL,"
        "completed INTEGER DEFAULT 0"
        ");";

    char *errmsg = NULL;
    rc = sqlite3_exec(db, sql_create, 0, 0, &errmsg);
    if (rc != SQLITE_OK)
    {
        char buf[512];
        sprintf(buf, "SQL error: %s", errmsg ? errmsg : "unknown");
        MessageBox(NULL, buf, "DB Error", MB_OK | MB_ICONERROR);
        if (errmsg)
            sqlite3_free(errmsg);
        return rc;
    }
    return SQLITE_OK;
}

void CloseDB()
{
    if (db)
        sqlite3_close(db);
    db = NULL;
}

void ClearTasksArray()
{
    taskCount = 0;
    memset(tasks, 0, sizeof(tasks));
}

int LoadTasksFromDB()
{
    ClearTasksArray();

    const char *sql_select = "SELECT id, task, completed FROM tasks ORDER BY id;";
    sqlite3_stmt *stmt;

    int rc = sqlite3_prepare_v2(db, sql_select, -1, &stmt, NULL);
    if (rc != SQLITE_OK)
    {
        char buf[256];
        sprintf(buf, "Failed to prepare select: %s", sqlite3_errmsg(db));
        MessageBox(NULL, buf, "DB Error", MB_OK | MB_ICONERROR);
        return rc;
    }

    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW)
    {
        if (taskCount >= MAX_TASKS)
            break;
        tasks[taskCount].id = sqlite3_column_int(stmt, 0);

        const unsigned char *txt = sqlite3_column_text(stmt, 1);
        strncpy(tasks[taskCount].task, txt ? (const char *)txt : "", sizeof(tasks[taskCount].task) - 1);
        tasks[taskCount].task[sizeof(tasks[taskCount].task) - 1] = '\0';

        tasks[taskCount].completed = sqlite3_column_int(stmt, 2);
        taskCount++;
    }

    sqlite3_finalize(stmt);
    return SQLITE_OK;
}

int AddTaskToDB(const char *text)
{
    const char *sql_insert = "INSERT INTO tasks (task, completed) VALUES (?, 0);";
    sqlite3_stmt *stmt;

    int rc = sqlite3_prepare_v2(db, sql_insert, -1, &stmt, NULL);
    if (rc != SQLITE_OK)
        return rc;

    sqlite3_bind_text(stmt, 1, text, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);

    sqlite3_finalize(stmt);
    return (rc == SQLITE_DONE) ? SQLITE_OK : rc;
}

int DeleteTaskFromDBById(int id)
{
    const char *sql_delete = "DELETE FROM tasks WHERE id = ?;";
    sqlite3_stmt *stmt;

    int rc = sqlite3_prepare_v2(db, sql_delete, -1, &stmt, NULL);
    if (rc != SQLITE_OK)
        return rc;

    sqlite3_bind_int(stmt, 1, id);
    rc = sqlite3_step(stmt);

    sqlite3_finalize(stmt);
    return (rc == SQLITE_DONE) ? SQLITE_OK : rc;
}

int ClearTasksDB()
{
    const char *sql_clear = "DELETE FROM tasks;";
    char *errmsg = NULL;

    int rc = sqlite3_exec(db, sql_clear, 0, 0, &errmsg);
    if (rc != SQLITE_OK)
    {
        if (errmsg)
            sqlite3_free(errmsg);
        return rc;
    }

    // Reset autoincrement
    rc = sqlite3_exec(db, "DELETE FROM sqlite_sequence WHERE name='tasks';", 0, 0, &errmsg);
    if (rc != SQLITE_OK && errmsg)
        sqlite3_free(errmsg);

    return SQLITE_OK;
}

/* ---------- UI / List handling ---------- */

void RefreshTaskList()
{
    SendMessage(hTaskList, LB_RESETCONTENT, 0, 0);

    for (int i = 0; i < taskCount; i++)
    {
        char numberedText[512];
        snprintf(numberedText, sizeof(numberedText), "Task-%d: %s", i + 1, tasks[i].task);
        SendMessage(hTaskList, LB_ADDSTRING, 0, (LPARAM)numberedText);
    }
}

void AddTask()
{
    char text[256];
    GetWindowText(hTaskInput, text, sizeof(text));
    if (strlen(text) == 0)
        return;

    if (taskCount >= MAX_TASKS)
    {
        MessageBox(NULL, "Maximum tasks reached.", "Info", MB_OK | MB_ICONINFORMATION);
        return;
    }

    int rc = AddTaskToDB(text);
    if (rc != SQLITE_OK)
    {
        char buf[256];
        sprintf(buf, "Failed to add task to DB (rc=%d).", rc);
        MessageBox(NULL, buf, "DB Error", MB_OK | MB_ICONERROR);
        return;
    }

    LoadTasksFromDB();
    RefreshTaskList();
    SetWindowText(hTaskInput, "");
}

void DeleteTask()
{
    int index = (int)SendMessage(hTaskList, LB_GETCURSEL, 0, 0);
    if (index == LB_ERR || index < 0 || index >= taskCount)
        return;

    int rc = DeleteTaskFromDBById(tasks[index].id);
    if (rc != SQLITE_OK)
    {
        char buf[256];
        sprintf(buf, "Failed to delete task (rc=%d).", rc);
        MessageBox(NULL, buf, "DB Error", MB_OK | MB_ICONERROR);
        return;
    }

    LoadTasksFromDB();
    RefreshTaskList();
}

void ClearTasks()
{
    if (MessageBox(NULL, "Are you sure you want to clear all tasks?", "Confirm", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;

    int rc = ClearTasksDB();
    if (rc != SQLITE_OK)
    {
        MessageBox(NULL, "Failed to clear tasks from DB.", "DB Error", MB_OK | MB_ICONERROR);
        return;
    }

    LoadTasksFromDB();
    RefreshTaskList();
}

/* ---------- Window Proc ---------- */

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        CreateWindow("STATIC", "TO-DO LIST APP",
                     WS_VISIBLE | WS_CHILD | SS_CENTER,
                     0, 0, 800, 40, hwnd, NULL, NULL, NULL);

        CreateWindow("STATIC", "Enter Task:", WS_CHILD | WS_VISIBLE, 20, 50, 100, 30, hwnd, NULL, NULL, NULL);
        hTaskInput = CreateWindowEx(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                                    130, 50, 500, 25, hwnd, NULL, NULL, NULL);

        CreateWindow("BUTTON", "Add Task", WS_CHILD | WS_VISIBLE, 650, 50, 100, 25, hwnd, (HMENU)ID_ADD, NULL, NULL);

        hTaskList = CreateWindow("LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_BORDER | LBS_NOTIFY | LBS_HASSTRINGS | WS_VSCROLL,
                                 20, 90, 730, 250, hwnd, NULL, NULL, NULL);

        CreateWindow("BUTTON", "Delete Task", WS_CHILD | WS_VISIBLE, 250, 360, 100, 30, hwnd, (HMENU)ID_DELETE, NULL, NULL);
        CreateWindow("BUTTON", "Clear All", WS_CHILD | WS_VISIBLE, 400, 360, 100, 30, hwnd, (HMENU)ID_CLEAR, NULL, NULL);

        if (InitDB() == SQLITE_OK)
        {
            LoadTasksFromDB();
            RefreshTaskList();
        }
    }
    break;

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case ID_ADD:
            AddTask();
            break;
        case ID_DELETE:
            DeleteTask();
            break;
        case ID_CLEAR:
            ClearTasks();
            break;
        }
        break;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        break;

    case WM_DESTROY:
        CloseDB();
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }
    return 0;
}

/* ---------- WinMain ---------- */

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nCmdShow)
{
    WNDCLASS wc = {0};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "ToDoListApp";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);

    if (!RegisterClass(&wc))
    {
        MessageBox(NULL, "Failed to register window class.", "Error", MB_OK | MB_ICONERROR);
        return 0;
    }

    HWND hwnd = CreateWindow("ToDoListApp", "To-Do List (C Windows App)",
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             CW_USEDEFAULT, CW_USEDEFAULT, 800, 480,
                             NULL, NULL, hInst, NULL);

    if (!hwnd)
    {
        MessageBox(NULL, "Failed to create window.", "Error", MB_OK | MB_ICONERROR);
        return 0;
    }

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return (int)msg.wParam;
}