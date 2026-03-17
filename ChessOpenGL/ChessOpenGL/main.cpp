#undef UNICODE
#undef _UNICODE

#define _CRT_SECURE_NO_WARNINGS

#include <windows.h>
#include <gl/GL.h>
#include <gl/GLU.h>
#include <cmath>
#include <vector>
#include <fstream>
#include <sstream>
#include <cstring>

#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "glu32.lib")

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

// ================= ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ =================
HWND hWnd;          // Дескриптор окна
HDC hDC;            // Контекст устройства
HGLRC hRC;          // Контекст OpenGL

int winW = 800;     // Ширина окна
int winH = 600;     // Высота окна
bool rotatingCamera = false;  // Флаг вращения камеры (правая кнопка мыши)
bool gameOver = false;        // Флаг завершения игры

// Матрицы и вьюпорт для пикинга (преобразования координат мыши)
GLdouble projectionMatrix[16];
GLdouble modelViewMatrix[16];
GLint viewport[4];

// Типы фигур
enum PieceType { EMPTY, PAWN, ROOK, KNIGHT, BISHOP, QUEEN, KING };

// Структура фигуры: тип и цвет (true = белые)
struct Piece {
    int type;
    bool white;
};

// Доска 8x8
Piece board[8][8];
int selectedFile = -1;   // Выбранная клетка (файл и ранг)
int selectedRank = -1;
bool highlight[8][8] = {};  // Подсветка возможных ходов
bool currentTurn = true;     // true = белые, false = чёрные

GLuint boardTex = 0;   // Текстура доски

// Параметры камеры
float camX = 0.0f, camY = 6.0f, camZ = 8.0f;
float yaw = -90.0f, pitch = 0.0f;
float speed = 0.05f, sensitivity = 0.1f;
float dirX = 0, dirY = 0, dirZ = -1;

// ================= МОДЕЛИ ФИГУР =================
// Вершина и грань для модели
struct Vertex { float x, y, z; };
struct Face { int a, b, c; };

// Модель: список вершин и граней
struct Model {
    std::vector<Vertex> verts;
    std::vector<Face> faces;
};

// Модели для каждого типа фигур
Model pawnModel, rookModel, knightModel, bishopModel, queenModel, kingModel;

// Вспомогательная структура для трёхмерной точки
struct Vec3 { float x, y, z; };

// ================= УТИЛИТНЫЕ ФУНКЦИИ =================

// Получить мировую X-координату центра клетки по её файлу (0-7)
float GetCellX(int file) {
    float boardInner = 3.3f;
    float cell = (boardInner * 2) / 8.0f;
    return -boardInner + (file + 0.5f) * cell;
}

// Получить мировую Z-координату центра клетки по её рангу (0-7)
float GetCellZ(int rank) {
    float boardInner = 3.3f;
    float cell = (boardInner * 2) / 8.0f;
    return -boardInner + (rank + 0.5f) * cell;
}

// Получить позицию центра клетки (x, y, z)
Vec3 GetCellPosition(int file, int rank) {
    return { GetCellX(file), 0.2f, GetCellZ(rank) };
}

// Сбросить подсветку всех клеток
void ClearHighlights() {
    for (int r = 0; r < 8; r++)
        for (int f = 0; f < 8; f++)
            highlight[r][f] = false;
}

// ================= ПИКИНГ (определение клетки по клику мыши) =================
bool PickSquare(int mouseX, int mouseY, int& outF, int& outR) {
    GLdouble winX = mouseX;
    GLdouble winY = viewport[3] - mouseY;  // инвертируем Y для OpenGL
    GLfloat depth;

    // Читаем значение глубины в точке клика
    glReadPixels((int)winX, (int)winY, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
    if (depth >= 0.999f || depth <= 0.001f) return false;  // клик по фону

    // Преобразуем экранные координаты в мировые
    GLdouble posX, posY, posZ;
    gluUnProject(winX, winY, depth, modelViewMatrix, projectionMatrix, viewport, &posX, &posY, &posZ);

    float boardInner = 3.3f;
    float cell = (boardInner * 2) / 8.0f;
    int f = (int)((posX + boardInner) / cell);
    int r = (int)((posZ + boardInner) / cell);

    // Проверка границ
    if (f < 0) f = 0;
    if (f > 7) f = 7;
    if (r < 0) r = 0;
    if (r > 7) r = 7;

    // Применяем поворот на 180° для соответствия визуальной ориентации
    outF = f;
    outR = r;

    return true;
}

// ================= ШАХМАТНАЯ ЛОГИКА =================

// Проверка, атакована ли клетка (file, rank) фигурами цвета byWhite
bool IsSquareAttacked(int file, int rank, bool byWhite, Piece board[8][8]) {
    int pawnDir = byWhite ? 1 : -1; // для атаки: белые пешки бьют снизу вверх (rank+1), чёрные сверху вниз (rank-1)
    if (rank + pawnDir >= 0 && rank + pawnDir < 8) {
        if (file > 0 && board[rank + pawnDir][file - 1].type == PAWN && board[rank + pawnDir][file - 1].white == byWhite) return true;
        if (file < 7 && board[rank + pawnDir][file + 1].type == PAWN && board[rank + pawnDir][file + 1].white == byWhite) return true;
    }

    // Кони
    int knightMoves[8][2] = { {2,1},{2,-1},{-2,1},{-2,-1},{1,2},{1,-2},{-1,2},{-1,-2} };
    for (auto& mv : knightMoves) {
        int nr = rank + mv[1], nf = file + mv[0];
        if (nr >= 0 && nr < 8 && nf >= 0 && nf < 8)
            if (board[nr][nf].type == KNIGHT && board[nr][nf].white == byWhite) return true;
    }

    // Ладья и ферзь (горизонтали/вертикали)
    int rookDirs[4][2] = { {1,0},{-1,0},{0,1},{0,-1} };
    for (auto& d : rookDirs) {
        int nf = file + d[0], nr = rank + d[1];
        while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
            if (board[nr][nf].type != EMPTY) {
                if (board[nr][nf].white == byWhite && (board[nr][nf].type == ROOK || board[nr][nf].type == QUEEN)) return true;
                break;
            }
            nf += d[0]; nr += d[1];
        }
    }

    // Слон и ферзь (диагонали)
    int bishopDirs[4][2] = { {1,1},{1,-1},{-1,1},{-1,-1} };
    for (auto& d : bishopDirs) {
        int nf = file + d[0], nr = rank + d[1];
        while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
            if (board[nr][nf].type != EMPTY) {
                if (board[nr][nf].white == byWhite && (board[nr][nf].type == BISHOP || board[nr][nf].type == QUEEN)) return true;
                break;
            }
            nf += d[0]; nr += d[1];
        }
    }

    // Король
    for (int dr = -1; dr <= 1; dr++)
        for (int df = -1; df <= 1; df++) {
            if (dr == 0 && df == 0) continue;
            int nr = rank + dr, nf = file + df;
            if (nr >= 0 && nr < 8 && nf >= 0 && nf < 8)
                if (board[nr][nf].type == KING && board[nr][nf].white == byWhite) return true;
        }
    return false;
}

// Проверка, не оставит ли ход своего короля под шахом
bool SimulateMoveAndCheckSafety(int fromF, int fromR, int toF, int toR, Piece board[8][8], bool isWhite) {
    Piece temp[8][8];
    memcpy(temp, board, sizeof(Piece) * 64);
    temp[toR][toF] = temp[fromR][fromF];
    temp[fromR][fromF] = { EMPTY, false };
    int kingR = -1, kingF = -1;
    for (int r = 0; r < 8 && kingR == -1; r++)
        for (int f = 0; f < 8; f++)
            if (temp[r][f].type == KING && temp[r][f].white == isWhite) { kingR = r; kingF = f; break; }
    return !IsSquareAttacked(kingF, kingR, !isWhite, temp);
}

// Генерация возможных ходов для фигуры на клетке (f, r) и подсветка их
void GenerateMoves(int f, int r) {
    ClearHighlights();
    Piece p = board[r][f];
    if (p.type == EMPTY) return;

    // --- Пешка ---
    if (p.type == PAWN) {
        int dir = p.white ? -1 : 1; // белые вниз (уменьшение r), чёрные вверх (увеличение r)
        // обычный ход
        if (r + dir >= 0 && r + dir < 8 && board[r + dir][f].type == EMPTY) {
            if (SimulateMoveAndCheckSafety(f, r, f, r + dir, board, p.white))
                highlight[r + dir][f] = true;
        }
        // двойной ход с начальной позиции
        if ((p.white && r == 6) || (!p.white && r == 1)) {
            if (board[r + dir][f].type == EMPTY && board[r + 2 * dir][f].type == EMPTY) {
                if (SimulateMoveAndCheckSafety(f, r, f, r + 2 * dir, board, p.white))
                    highlight[r + 2 * dir][f] = true;
            }
        }
        // взятие
        for (int df : {-1, 1}) {
            int nf = f + df, nr = r + dir;
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                if (board[nr][nf].type != EMPTY && board[nr][nf].white != p.white && board[nr][nf].type != KING) {
                    if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white))
                        highlight[nr][nf] = true;
                }
            }
        }
    }

    // --- Конь ---
    if (p.type == KNIGHT) {
        int moves[8][2] = { {2,1},{2,-1},{-2,1},{-2,-1},{1,2},{1,-2},{-1,2},{-1,-2} };
        for (auto& mv : moves) {
            int nf = f + mv[0], nr = r + mv[1];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                // Можно ходить на пустую клетку или на фигуру противника, кроме короля
                if (board[nr][nf].type == EMPTY || (board[nr][nf].white != p.white && board[nr][nf].type != KING)) {
                    if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white))
                        highlight[nr][nf] = true;
                }
            }
        }
    }

    // --- Слон и ферзь (диагонали) ---
    if (p.type == BISHOP || p.type == QUEEN) {
        int dirs[4][2] = { {1,1},{1,-1},{-1,1},{-1,-1} };
        for (auto& d : dirs) {
            int nf = f + d[0], nr = r + d[1];
            while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                if (board[nr][nf].type == EMPTY) {
                    if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white))
                        highlight[nr][nf] = true;
                }
                else {
                    // Если вражеская фигура и не король – можно взять, дальше не идём
                    if (board[nr][nf].white != p.white && board[nr][nf].type != KING) {
                        if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white))
                            highlight[nr][nf] = true;
                    }
                    break;
                }
                nf += d[0]; nr += d[1];
            }
        }
    }

    // --- Ладья и ферзь (горизонтали/вертикали) ---
    if (p.type == ROOK || p.type == QUEEN) {
        int dirs[4][2] = { {1,0},{-1,0},{0,1},{0,-1} };
        for (auto& d : dirs) {
            int nf = f + d[0], nr = r + d[1];
            while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                if (board[nr][nf].type == EMPTY) {
                    if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white))
                        highlight[nr][nf] = true;
                }
                else {
                    if (board[nr][nf].white != p.white && board[nr][nf].type != KING) {
                        if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white))
                            highlight[nr][nf] = true;
                    }
                    break;
                }
                nf += d[0]; nr += d[1];
            }
        }
    }

    // --- Король ---
    if (p.type == KING) {
        for (int dr = -1; dr <= 1; dr++) {
            for (int df = -1; df <= 1; df++) {
                if (dr == 0 && df == 0) continue;
                int nf = f + df, nr = r + dr;
                if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                    if (board[nr][nf].type == EMPTY || (board[nr][nf].white != p.white && board[nr][nf].type != KING)) {
                        if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white))
                            highlight[nr][nf] = true;
                    }
                }
            }
        }
    }
}

// Проверка, есть ли у стороны white хотя бы один легальный ход
bool HasLegalMoves(bool white) {
    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            Piece p = board[r][f];
            if (p.type == EMPTY || p.white != white) continue;
            // Здесь полный перебор всех возможных ходов (аналогично GenerateMoves)
            if (p.type == PAWN) {
                int dir = p.white ? -1 : 1; // белые вниз (уменьшение r), чёрные вверх (увеличение r)
                // обычный ход
                if (r + dir >= 0 && r + dir < 8 && board[r + dir][f].type == EMPTY) {
                    if (SimulateMoveAndCheckSafety(f, r, f, r + dir, board, p.white))
                        highlight[r + dir][f] = true;
                }
                // двойной ход с начальной позиции
                if ((p.white && r == 6) || (!p.white && r == 1)) {
                    if (board[r + dir][f].type == EMPTY && board[r + 2 * dir][f].type == EMPTY) {
                        if (SimulateMoveAndCheckSafety(f, r, f, r + 2 * dir, board, p.white))
                            highlight[r + 2 * dir][f] = true;
                    }
                }
                // взятие
                for (int df : {-1, 1}) {
                    int nf = f + df, nr = r + dir;
                    if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                        if (board[nr][nf].type != EMPTY && board[nr][nf].white != p.white && board[nr][nf].type != KING) {
                            if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white))
                                highlight[nr][nf] = true;
                        }
                    }
                }
            }
            if (p.type == KNIGHT) {
                int moves[8][2] = { {2,1},{2,-1},{-2,1},{-2,-1},{1,2},{1,-2},{-1,2},{-1,-2} };
                for (auto& mv : moves) {
                    int nf = f + mv[0], nr = r + mv[1];
                    if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                        if (board[nr][nf].type == EMPTY || board[nr][nf].white != p.white) {
                            if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white)) return true;
                        }
                    }
                }
            }
            if (p.type == BISHOP || p.type == QUEEN) {
                int dirs[4][2] = { {1,1},{1,-1},{-1,1},{-1,-1} };
                for (auto& d : dirs) {
                    int nf = f + d[0], nr = r + d[1];
                    while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                        if (board[nr][nf].type == EMPTY) {
                            if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white)) return true;
                        }
                        else {
                            if (board[nr][nf].white != p.white) {
                                if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white)) return true;
                            }
                            break;
                        }
                        nf += d[0]; nr += d[1];
                    }
                }
            }
            if (p.type == ROOK || p.type == QUEEN) {
                int dirs[4][2] = { {1,0},{-1,0},{0,1},{0,-1} };
                for (auto& d : dirs) {
                    int nf = f + d[0], nr = r + d[1];
                    while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                        if (board[nr][nf].type == EMPTY) {
                            if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white)) return true;
                        }
                        else {
                            if (board[nr][nf].white != p.white) {
                                if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white)) return true;
                            }
                            break;
                        }
                        nf += d[0]; nr += d[1];
                    }
                }
            }
            if (p.type == KING) {
                for (int dr = -1; dr <= 1; dr++) {
                    for (int df = -1; df <= 1; df++) {
                        if (dr == 0 && df == 0) continue;
                        int nf = f + df, nr = r + dr;
                        if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                            if (board[nr][nf].type == EMPTY || board[nr][nf].white != p.white) {
                                if (SimulateMoveAndCheckSafety(f, r, nf, nr, board, p.white)) return true;
                            }
                        }
                    }
                }
            }
        }
    }
    return false;
}

// Проверка окончания игры после хода (мат, пат, победа при взятии короля)
void CheckGameOverAfterMove() {
    bool opponent = currentTurn; // противник должен ходить

    if (!HasLegalMoves(opponent)) {
        // Ищем короля противника
        int kingR = -1, kingF = -1;
        for (int r = 0; r < 8; r++) {
            for (int f = 0; f < 8; f++) {
                if (board[r][f].type == KING && board[r][f].white == opponent) {
                    kingR = r; kingF = f; break;
                }
            }
            if (kingR != -1) break;
        }

        if (kingR == -1) {
            // Король отсутствует – победа текущего игрока
            SetWindowText(hWnd, opponent ? "WHITE WINS" : "BLACK WINS");
            gameOver = true;
            return;
        }
        bool inCheck = IsSquareAttacked(kingF, kingR, !opponent, board);
        if (inCheck) {
            SetWindowText(hWnd, opponent ? "BLACK WINS BY CHECKMATE" : "WHITE WINS BY CHECKMATE");
        }
        else {
            SetWindowText(hWnd, "STALEMATE");
        }
        gameOver = true;
    }
}

// ================= ЗАГРУЗКА ТЕКСТУРЫ =================
GLuint LoadTexture(const char* path) {
    int w, h, c;
    unsigned char* data = stbi_load(path, &w, &h, &c, 0);
    if (!data) {
        return 0;
    }
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, c == 4 ? GL_RGBA : GL_RGB, w, h, 0,
        c == 4 ? GL_RGBA : GL_RGB, GL_UNSIGNED_BYTE, data);
    stbi_image_free(data);
    return tex;
}

// ================= ЗАГРУЗКА МОДЕЛЕЙ ИЗ OBJ =================
Model LoadOBJ(const char* path) {
    Model m;
    std::ifstream file(path);
    std::string line;
    if (!file.is_open()) {
        return m;
    }

    while (getline(file, line)) {
        std::stringstream ss(line);
        std::string type;
        ss >> type;

        if (type == "v") {          // Вершина
            Vertex v;
            ss >> v.x >> v.y >> v.z;
            m.verts.push_back(v);
        }
        else if (type == "f") {     // Грань (индексы вершин)
            std::vector<int> indices;
            std::string vert;
            while (ss >> vert) {
                size_t slash = vert.find('/');
                if (slash != std::string::npos)
                    vert = vert.substr(0, slash);  // отбрасываем текстурные координаты и нормали
                indices.push_back(std::stoi(vert) - 1);
            }
            for (size_t i = 1; i + 1 < indices.size(); i++) {
                Face f;
                f.a = indices[0];
                f.b = indices[i];
                f.c = indices[i + 1];
                m.faces.push_back(f);
            }
        }
    }
    return m;
}

// ================= РИСОВАНИЕ МОДЕЛИ С ВЫЧИСЛЕНИЕМ НОРМАЛЕЙ =================
void DrawModel(const Model& m) {
    if (m.verts.empty() || m.faces.empty()) return;
    glBegin(GL_TRIANGLES);
    for (auto& f : m.faces) {
        const Vertex& v1 = m.verts[f.a];
        const Vertex& v2 = m.verts[f.b];
        const Vertex& v3 = m.verts[f.c];

        // Вычисляем нормаль грани (векторное произведение)
        float ux = v2.x - v1.x, uy = v2.y - v1.y, uz = v2.z - v1.z;
        float vx = v3.x - v1.x, vy = v3.y - v1.y, vz = v3.z - v1.z;
        float nx = uy * vz - uz * vy;
        float ny = uz * vx - ux * vz;
        float nz = ux * vy - uy * vx;

        // Нормализуем
        float len = sqrt(nx * nx + ny * ny + nz * nz);
        if (len != 0.0f) {
            nx /= len; ny /= len; nz /= len;
        }

        glNormal3f(nx, ny, nz);
        glVertex3f(v1.x, v1.y, v1.z);
        glVertex3f(v2.x, v2.y, v2.z);
        glVertex3f(v3.x, v3.y, v3.z);
    }
    glEnd();
}

// Получить модель по типу фигуры
Model* GetModel(int type) {
    switch (type) {
    case PAWN:   return &pawnModel;
    case ROOK:   return &rookModel;
    case KNIGHT: return &knightModel;
    case BISHOP: return &bishopModel;
    case QUEEN:  return &queenModel;
    case KING:   return &kingModel;
    }
    return nullptr;
}


// Построение матрицы тени для плоскости и источника света
void ShadowMatrix(float shadowMat[16], float light[4], float plane[4]) {
    float dot = plane[0] * light[0] + plane[1] * light[1] + plane[2] * light[2] + plane[3] * light[3];
    shadowMat[0] = dot - light[0] * plane[0];
    shadowMat[4] = 0.f - light[0] * plane[1];
    shadowMat[8] = 0.f - light[0] * plane[2];
    shadowMat[12] = 0.f - light[0] * plane[3];

    shadowMat[1] = 0.f - light[1] * plane[0];
    shadowMat[5] = dot - light[1] * plane[1];
    shadowMat[9] = 0.f - light[1] * plane[2];
    shadowMat[13] = 0.f - light[1] * plane[3];

    shadowMat[2] = 0.f - light[2] * plane[0];
    shadowMat[6] = 0.f - light[2] * plane[1];
    shadowMat[10] = dot - light[2] * plane[2];
    shadowMat[14] = 0.f - light[2] * plane[3];

    shadowMat[3] = 0.f - light[3] * plane[0];
    shadowMat[7] = 0.f - light[3] * plane[1];
    shadowMat[11] = 0.f - light[3] * plane[2];
    shadowMat[15] = dot - light[3] * plane[3];
}

// Рисование теней фигур
void DrawPieceShadows(float lightPos[4]) {
    float plane[4] = { 0,1,0,0 }; // плоскость доски y=0
    float mat[16];
    ShadowMatrix(mat, lightPos, plane);

    glDisable(GL_LIGHTING);
    glColor4f(0, 0, 0, 0.18f); // полупрозрачный чёрный
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -1.0f); // смещение для борьбы с наложением
    glPushMatrix();
    glMultMatrixf(mat); // применяем матрицу тени

    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            Piece pc = board[r][f];
            if (pc.type == EMPTY) continue;
            Vec3 p = GetCellPosition(f, r);
            Model* m = GetModel(pc.type);
            if (!m || m->verts.empty()) continue;
            glPushMatrix();
            glTranslatef(p.x, p.y, p.z);
            glScalef(0.45f, 0.45f, 0.45f);
            DrawModel(*m);
            glPopMatrix();
        }
    }

    glPopMatrix();
    glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_LIGHTING);
}

// 3D ДОСКА С БОРТИКАМИ 
void DrawBoard3D() {
    float boardSize = 4.0f;
    float boardHeight = 0.4f;

    // Верхняя поверхность с текстурой (поворот на 180°)
    // Верхняя поверхность (стандартная ориентация, возможно горизонтальное отражение)
    if (boardTex) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, boardTex);
    }
    glColor3f(1, 1, 1);
    glBegin(GL_QUADS);
    glNormal3f(0.0f, 1.0f, 0.0f);

    //  буквы на доске 
    glTexCoord2f(0, 0); glVertex3f(-boardSize, 0.0f, -boardSize);
    glTexCoord2f(1, 0); glVertex3f(boardSize, 0.0f, -boardSize);
    glTexCoord2f(1, 1); glVertex3f(boardSize, 0.0f, boardSize);
    glTexCoord2f(0, 1); glVertex3f(-boardSize, 0.0f, boardSize);

    glEnd();
    if (boardTex) glDisable(GL_TEXTURE_2D);

    // Бортики (серые)
    glColor3f(0.6f, 0.6f, 0.6f);
    glBegin(GL_QUADS);
    // Передняя
    glNormal3f(0.0f, 0.0f, 1.0f);
    glVertex3f(-boardSize, -boardHeight, boardSize);
    glVertex3f(boardSize, -boardHeight, boardSize);
    glVertex3f(boardSize, 0.0f, boardSize);
    glVertex3f(-boardSize, 0.0f, boardSize);
    // Задняя
    glNormal3f(0.0f, 0.0f, -1.0f);
    glVertex3f(-boardSize, -boardHeight, -boardSize);
    glVertex3f(-boardSize, 0.0f, -boardSize);
    glVertex3f(boardSize, 0.0f, -boardSize);
    glVertex3f(boardSize, -boardHeight, -boardSize);
    // Левая
    glNormal3f(-1.0f, 0.0f, 0.0f);
    glVertex3f(-boardSize, -boardHeight, -boardSize);
    glVertex3f(-boardSize, -boardHeight, boardSize);
    glVertex3f(-boardSize, 0.0f, boardSize);
    glVertex3f(-boardSize, 0.0f, -boardSize);
    // Правая
    glNormal3f(1.0f, 0.0f, 0.0f);
    glVertex3f(boardSize, -boardHeight, -boardSize);
    glVertex3f(boardSize, 0.0f, -boardSize);
    glVertex3f(boardSize, 0.0f, boardSize);
    glVertex3f(boardSize, -boardHeight, boardSize);
    glEnd();

    // Дно
    glBegin(GL_QUADS);
    glNormal3f(0.0f, -1.0f, 0.0f);
    glVertex3f(-boardSize, -boardHeight, -boardSize);
    glVertex3f(boardSize, -boardHeight, -boardSize);
    glVertex3f(boardSize, -boardHeight, boardSize);
    glVertex3f(-boardSize, -boardHeight, boardSize);
    glEnd();
}

// ================= РИСОВАНИЕ ФИГУР =================
void DrawPieces() {
    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            Piece pc = board[r][f];
            if (pc.type == EMPTY) continue;
            Vec3 p = GetCellPosition(f, r);
            float color = pc.white ? 1.0f : 0.3f; // белые светлые, чёрные тёмные
            glColor3f(color, color, color);
            Model* m = GetModel(pc.type);
            if (!m || m->verts.empty()) continue;
            glPushMatrix();
            glTranslatef(p.x, p.y, p.z);
            glScalef(0.45f, 0.45f, 0.45f);
            DrawModel(*m);
            glPopMatrix();
        }
    }
}

// ================= ПОДСВЕТКА ВОЗМОЖНЫХ ХОДОВ =================
void DrawHighlights() {
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0, 1, 0, 0.3f); // полупрозрачный зелёный
    float boardInner = 3.3f;
    float cell = (boardInner * 2) / 8.0f;
    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            if (!highlight[r][f]) continue;
            float x = -boardInner + (f + 0.5f) * cell;
            float z = -boardInner + (r + 0.5f) * cell;
            glBegin(GL_QUADS);
            glVertex3f(x - cell / 2, 0.01f, z - cell / 2);
            glVertex3f(x + cell / 2, 0.01f, z - cell / 2);
            glVertex3f(x + cell / 2, 0.01f, z + cell / 2);
            glVertex3f(x - cell / 2, 0.01f, z + cell / 2);
            glEnd();
        }
    }
    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

// ================= ИНИЦИАЛИЗАЦИЯ ПОЗИЦИЙ НА ДОСКЕ =================
void InitBoard() {
    for (int r = 0; r < 8; r++)
        for (int f = 0; f < 8; f++)
            board[r][f] = { EMPTY, false };

    // Пешки
    for (int i = 0; i < 8; i++) {
        board[6][i] = { PAWN, true };   // белые пешки на 7-м ряду (индекс 6)
        board[1][i] = { PAWN, false };  // чёрные пешки на 2-м ряду (индекс 1)
    }
    // Ладьи
    board[7][0] = board[7][7] = { ROOK, true };   // белые ладьи на 8-м ряду
    board[0][0] = board[0][7] = { ROOK, false };  // чёрные ладьи на 1-м ряду
    // Кони
    board[7][1] = board[7][6] = { KNIGHT, true };
    board[0][1] = board[0][6] = { KNIGHT, false };
    // Слоны
    board[7][2] = board[7][5] = { BISHOP, true };
    board[0][2] = board[0][5] = { BISHOP, false };
    // Ферзи и короли
    board[7][3] = { QUEEN, true };   // ферзь белых на d8 (индекс 3)
    board[7][4] = { KING, true };    // король белых на e8
    board[0][3] = { QUEEN, false };  // ферзь чёрных на d1
    board[0][4] = { KING, false };   // король чёрных на e1
}

// ================= УПРАВЛЕНИЕ КАМЕРОЙ =================
void UpdateCamera() {
    float radYaw = yaw * 3.14159f / 180.0f;
    float forwardX = cos(radYaw);
    float forwardZ = sin(radYaw);

    if (GetAsyncKeyState('W') & 0x8000) { camX += forwardX * speed; camZ += forwardZ * speed; }
    if (GetAsyncKeyState('S') & 0x8000) { camX -= forwardX * speed; camZ -= forwardZ * speed; }
    if (GetAsyncKeyState('A') & 0x8000) { camX += forwardZ * speed; camZ -= forwardX * speed; }
    if (GetAsyncKeyState('D') & 0x8000) { camX -= forwardZ * speed; camZ += forwardX * speed; }
}

void UpdateMouse() {
    if (!rotatingCamera) return;

    RECT rect;
    GetClientRect(hWnd, &rect);
    POINT center = { (rect.right - rect.left) / 2, (rect.bottom - rect.top) / 2 };
    POINT mouse;
    GetCursorPos(&mouse);
    ScreenToClient(hWnd, &mouse);

    yaw += (mouse.x - center.x) * sensitivity;
    pitch += (center.y - mouse.y) * sensitivity;
    if (pitch > 89.0f) pitch = 89.0f;
    if (pitch < -89.0f) pitch = -89.0f;

    float ry = yaw * 3.14159f / 180.0f;
    float rp = pitch * 3.14159f / 180.0f;
    dirX = cos(ry) * cos(rp);
    dirY = sin(rp);
    dirZ = sin(ry) * cos(rp);

    ClientToScreen(hWnd, &center);
    SetCursorPos(center.x, center.y);
}

// ================= ОСНОВНАЯ ФУНКЦИЯ РЕНДЕРИНГА =================
void Render() {
    UpdateMouse();
    UpdateCamera();

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Установка матриц проекции и вида
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(45.0, (double)winW / winH, 0.1, 100.0);
    glGetDoublev(GL_PROJECTION_MATRIX, projectionMatrix);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    gluLookAt(camX, camY, camZ, camX + dirX, camY + dirY, camZ + dirZ, 0.0, 1.0, 0.0);
    glGetDoublev(GL_MODELVIEW_MATRIX, modelViewMatrix);
    glGetIntegerv(GL_VIEWPORT, viewport);



    // Настройка освещения
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    GLfloat lightPos[] = { 5.0f, 10.0f, 5.0f, 1.0f };
    GLfloat lightAmbient[] = { 0.2f, 0.2f, 0.2f, 1.0f };
    GLfloat lightDiffuse[] = { 0.3f, 0.3f, 0.3f, 0.3f };
    glLightfv(GL_LIGHT0, GL_POSITION, lightPos);
    glLightfv(GL_LIGHT0, GL_AMBIENT, lightAmbient);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, lightDiffuse);

    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT, GL_AMBIENT_AND_DIFFUSE);

    // Рисование объектов
    DrawBoard3D();          // Доска с бортиками
    DrawPieceShadows(lightPos); // Тени от фигур
    DrawPieces();           // Сами фигуры
    DrawHighlights();       // Подсветка возможных ходов

    SwapBuffers(hDC);
}

// ================= ОБРАБОТЧИК СООБЩЕНИЙ ОКНА =================
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_SIZE: // Обработка изменения размера окна
        winW = LOWORD(lParam);       // Новая ширина окна
        winH = HIWORD(lParam);       // Новая высота окна
        glViewport(0, 0, winW, winH); // Меняем область вывода OpenGL
        return 0;

    case WM_RBUTTONDOWN: // Нажатие правой кнопки мыши – начинаем вращать камеру
        rotatingCamera = true;        // Включаем режим вращения
        ShowCursor(FALSE);            // Прячем курсор
        return 0;

    case WM_RBUTTONUP: // Отпускание правой кнопки – заканчиваем вращение
        rotatingCamera = false;       // Выключаем режим вращения
        ShowCursor(TRUE);             // Показываем курсор
        return 0;

    case WM_MOUSEWHEEL:
    {
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        float step = 0.5f;
        // Перемещаем камеру вдоль направления взгляда
        camX += dirX * step * (delta > 0 ? 1 : -1);
        camY += dirY * step * (delta > 0 ? 1 : -1);
        camZ += dirZ * step * (delta > 0 ? 1 : -1);

        // Вектор от камеры до центра доски (0,0,0)
        float toCenterX = -camX;
        float toCenterY = -camY;
        float toCenterZ = -camZ;
        float dist = sqrt(toCenterX * toCenterX + toCenterY * toCenterY + toCenterZ * toCenterZ);

        float minDist = 3.0f;   // минимальное расстояние (чтобы не войти внутрь доски)
        float maxDist = 25.0f;  // максимальное расстояние (far plane = 100, оставляем запас)

        if (dist < minDist) {
            // Слишком близко – отодвигаем
            float scale = minDist / dist;
            camX = -toCenterX * scale;
            camY = -toCenterY * scale;
            camZ = -toCenterZ * scale;
        }
        else if (dist > maxDist) {
            // Слишком далеко – приближаем
            float scale = maxDist / dist;
            camX = -toCenterX * scale;
            camY = -toCenterY * scale;
            camZ = -toCenterZ * scale;
        }
        return 0;
    }

    case WM_LBUTTONDOWN: // Нажатие левой кнопки мыши – выбор фигуры или ход
    {
        if (gameOver) {                // Если игра уже закончена – игнорируем клики
            return 0;
        }
        int mx = LOWORD(lParam);       // X-координата мыши в окне
        int my = HIWORD(lParam);       // Y-координата мыши в окне
        int f, r;                      // Для хранения файла и ранга клетки
        if (PickSquare(mx, my, f, r)) { // Определяем клетку по клику
            if (selectedFile == -1) {   // Ещё не выбрана фигура
                if (board[r][f].type != EMPTY && board[r][f].white == currentTurn) {
                    // Кликнули на свою фигуру – запоминаем её
                    selectedFile = f;
                    selectedRank = r;
                    GenerateMoves(f, r); // Генерируем и подсвечиваем возможные ходы
                }
            }
            else {                      // Уже есть выбранная фигура
                if (highlight[r][f]) {   // Кликнули на подсвеченную клетку – делаем ход
                    if (SimulateMoveAndCheckSafety(selectedFile, selectedRank, f, r, board, currentTurn)) {
                        // Ход безопасен – выполняем
                        board[r][f] = board[selectedRank][selectedFile];
                        board[selectedRank][selectedFile] = { EMPTY, false };
                        currentTurn = !currentTurn; // Передаём ход другому игроку
                        CheckGameOverAfterMove();   // Проверяем, не закончилась ли игра
                    }
                }
                // Сбрасываем выделение независимо от того, был ход или нет
                selectedFile = -1;
                selectedRank = -1;
                ClearHighlights();       // Убираем зелёную подсветку
            }
        }
        return 0;
    }

    case WM_KEYDOWN:                    // Нажатие клавиши на клавиатуре
        if (wParam == VK_ESCAPE)        // ESC – выход
            PostQuitMessage(0);
        return 0;

    case WM_CLOSE:                      // Закрытие окна через крестик
    case WM_DESTROY:                    // Уничтожение окна
        PostQuitMessage(0);
        return 0;
    }
    // Все остальные сообщения обрабатываются стандартным образом
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// ================= ТОЧКА ВХОДА =================
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    // Регистрация класса окна
    WNDCLASS wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "Chess3D";
    wc.style = CS_OWNDC;
    RegisterClass(&wc);

    // Создание окна
    hWnd = CreateWindow("Chess3D", "Chess 3D",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        100, 100, winW, winH, NULL, NULL, hInst, NULL);

    hDC = GetDC(hWnd);

    // Настройка формата пикселей
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;

    int pf = ChoosePixelFormat(hDC, &pfd);
    SetPixelFormat(hDC, pf, &pfd);

    // Создание контекста OpenGL
    hRC = wglCreateContext(hDC);
    wglMakeCurrent(hDC, hRC);

    // Включение теста глубины и установка цвета очистки
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.05f, 0.05f, 0.08f, 1.0f);

    // Загрузка текстур и моделей
    boardTex = LoadTexture("board.png");
    pawnModel = LoadOBJ("models/pawn.obj");
    rookModel = LoadOBJ("models/rook.obj");
    knightModel = LoadOBJ("models/knight.obj");
    bishopModel = LoadOBJ("models/bishop.obj");
    queenModel = LoadOBJ("models/queen.obj");
    kingModel = LoadOBJ("models/king.obj");

    // Инициализация доски
    InitBoard();

    // Главный цикл обработки сообщений
    MSG msg;
    while (true) {
        if (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) break;
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        else {
            Render(); // Отрисовка кадра
        }
    }

    // Освобождение ресурсов
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(hRC);
    ReleaseDC(hWnd, hDC);
    return 0;
}