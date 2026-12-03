#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SENSORES 10
#define MAX_ID_SENSOR 32
#define MAX_LEITURAS 20
#define TAM_LINHA 100
#define MAX_CAMPOS 4        // um a mais do que os 3 esperados, para detetar campos a mais
#define VALOR_MIN 0
#define VALOR_MAX 1023

#define FICHEIRO_SENSORES "sensores.csv"
#define CABECALHO_SENSORES "Nome,ganho,desvio,tMin,tMax"
#define CABECALHO_DADOS "sensor,instante,valor"

// ---------------------------------------------------------------------------
// Sensores
// ---------------------------------------------------------------------------

typedef struct {
    char id[MAX_ID_SENSOR];
    double ganho;
    double desvio;
    double temp_min;    // gama de funcionamento (°C)
    double temp_max;
} Sensor;

const Sensor *procurar_sensor(const Sensor sensores[], int num_sensores, const char *id)
{
    for (int s = 0; s < num_sensores; s++) {
        if (strcmp(id, sensores[s].id) == 0) {
            return &sensores[s];
        }
    }
    return NULL;
}

double converter_temperatura(const Sensor *sensor, int valor)
{
    return sensor->ganho * valor / VALOR_MAX + sensor->desvio;
}

int leitura_valida(const Sensor *sensor, int valor, double temperatura)
{
    return valor >= VALOR_MIN && valor <= VALOR_MAX
        && temperatura >= sensor->temp_min && temperatura <= sensor->temp_max;
}

static void remover_fim_linha(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

static int texto_para_double(const char *texto, double *numero)
{
    char *fim;

    if (texto == NULL || *texto == '\0') {
        return 0;
    }

    errno = 0;
    double val = strtod(texto, &fim);

    if (fim == texto || *fim != '\0' || errno == ERANGE || !isfinite(val)) {
        return 0;
    }

    *numero = val;
    return 1;
}

static int parse_linha_sensor(char *linha, Sensor *out)
{
    char *campos[6];
    int n = 0;
    char *p = linha;

    while (1) {
        char *virgula = strchr(p, ',');
        if (virgula != NULL) {
            *virgula = '\0';
        }
        if (n < 6) {
            campos[n] = p;
        }
        n++;
        if (virgula == NULL) {
            break;
        }
        p = virgula + 1;
    }

    if (n != 5 || campos[0][0] == '\0' || strlen(campos[0]) >= MAX_ID_SENSOR) {
        return 0;
    }

    double ganho, desvio, t_min, t_max;
    if (!texto_para_double(campos[1], &ganho)
        || !texto_para_double(campos[2], &desvio)
        || !texto_para_double(campos[3], &t_min)
        || !texto_para_double(campos[4], &t_max)) {
        return 0;
    }

    if (t_min > t_max) {
        return 0;
    }

    strcpy(out->id, campos[0]);
    out->ganho = ganho;
    out->desvio = desvio;
    out->temp_min = t_min;
    out->temp_max = t_max;
    return 1;
}

int carregar_sensores(const char *nome_ficheiro, Sensor sensores[], int max_sensores)
{
    FILE *fp = fopen(nome_ficheiro, "r");
    if (fp == NULL) {
        fprintf(stderr, "Erro: não foi possível abrir %s\n", nome_ficheiro);
        return -1;
    }

    char linha[TAM_LINHA * 2];
    if (fgets(linha, sizeof(linha), fp) == NULL) {
        fprintf(stderr, "Erro: ficheiro %s vazio ou sem dados\n", nome_ficheiro);
        fclose(fp);
        return -1;
    }

    remover_fim_linha(linha);
    if (strcmp(linha, CABECALHO_SENSORES) != 0) {
        fprintf(stderr, "Erro: cabeçalho inválido em %s\n", nome_ficheiro);
        fclose(fp);
        return -1;
    }

    int count = 0;
    int num_linha = 1;
    int tem_dados = 0;

    while (fgets(linha, sizeof(linha), fp) != NULL) {
        num_linha++;
        remover_fim_linha(linha);

        if (linha[0] == '\0') {
            continue;
        }

        tem_dados = 1;

        if (count >= max_sensores) {
            continue;
        }

        Sensor s;
        if (!parse_linha_sensor(linha, &s)) {
            fprintf(stderr, "Aviso: linha %d mal formatada em %s\n", num_linha, nome_ficheiro);
            continue;
        }

        sensores[count++] = s;
    }

    fclose(fp);

    if (!tem_dados || count == 0) {
        fprintf(stderr, "Erro: ficheiro %s não contém sensores válidos\n", nome_ficheiro);
        return -1;
    }

    return count;
}

// ---------------------------------------------------------------------------
// Leituras
// ---------------------------------------------------------------------------

typedef struct {
    const Sensor *sensor;
    int instante;
    int valor;
    double temperatura;
    int valida;         // 0 se estiver fora da gama do sensor
} Leitura;

typedef enum {
    LINHA_VAZIA,
    LINHA_FIM,
    LINHA_INVALIDA,
    SENSOR_DESCONHECIDO,
    LINHA_DUPLICADA,
    LEITURA_FORA_DA_GAMA,
    LEITURA_ACEITE
} Resultado;

// Separa a linha CSV por vírgulas (sem colapsar campos vazios).
int separar_campos_csv(char linha[], char *campos[], int max)
{
    remover_fim_linha(linha);
    if (linha[0] == '\0') {
        return 0;
    }

    int n = 0;
    char *p = linha;

    while (1) {
        char *virgula = strchr(p, ',');
        if (virgula != NULL) {
            *virgula = '\0';
        }
        if (n < max) {
            campos[n] = p;
        }
        n++;
        if (virgula == NULL) {
            break;
        }
        p = virgula + 1;
    }

    return n;
}

int texto_para_inteiro(const char *texto, int *numero)
{
    char *fim;

    if (texto == NULL || *texto == '\0') {
        return 0;
    }

    errno = 0;
    long n = strtol(texto, &fim, 10);

    if (fim == texto || *fim != '\0' || errno == ERANGE || n < INT_MIN || n > INT_MAX) {
        return 0;
    }

    *numero = (int)n;
    return 1;
}

int leitura_duplicada(const Leitura leituras[], int n, const Sensor *sensor, int instante)
{
    for (int i = 0; i < n; i++) {
        if (leituras[i].sensor == sensor && leituras[i].instante == instante) {
            return 1;
        }
    }
    return 0;
}

Resultado analisar_linha(char linha[], int cortada,
                         const Sensor sensores[], int num_sensores,
                         const Leitura leituras[], int n, Leitura *nova)
{
    char *campos[MAX_CAMPOS];
    int num_campos = separar_campos_csv(linha, campos, MAX_CAMPOS);
    int instante, valor;

    if (num_campos == 0 && !cortada) {
        return LINHA_VAZIA;
    }

    if (num_campos == 1 && !cortada && strcmp(campos[0], "FIM") == 0) {
        return LINHA_FIM;
    }

    if (num_campos >= 1) {
        const Sensor *sensor = procurar_sensor(sensores, num_sensores, campos[0]);
        if (sensor == NULL) {
            return SENSOR_DESCONHECIDO;
        }

        if (cortada || num_campos != 3
            || !texto_para_inteiro(campos[1], &instante)
            || !texto_para_inteiro(campos[2], &valor)) {
            return LINHA_INVALIDA;
        }

        if (leitura_duplicada(leituras, n, sensor, instante)) {
            return LINHA_DUPLICADA;
        }

        nova->sensor = sensor;
        nova->instante = instante;
        nova->valor = valor;
        nova->temperatura = converter_temperatura(sensor, valor);
        nova->valida = leitura_valida(sensor, valor, nova->temperatura);

        return nova->valida ? LEITURA_ACEITE : LEITURA_FORA_DA_GAMA;
    }

    return LINHA_INVALIDA;
}

// ---------------------------------------------------------------------------
// Entrada e saída
// ---------------------------------------------------------------------------

int ler_linha_stream(FILE *stream, char linha[], int tamanho, int *cortada)
{
    *cortada = 0;

    if (fgets(linha, tamanho, stream) == NULL) {
        return 0;
    }

    if (strchr(linha, '\n') == NULL) {
        int c;
        while ((c = fgetc(stream)) != '\n' && c != EOF) {
            if (c != '\r') {
                *cortada = 1;
            }
        }
    }

    return 1;
}

// Abre o ficheiro de dados: usa "arg_ficheiro" se válido; caso contrário pede ao utilizador.