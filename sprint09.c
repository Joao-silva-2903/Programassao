#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ID_SENSOR 32
#define MAX_LEITURAS 20
#define TAM_LINHA 100
#define MAX_CAMPOS 4        // um a mais do que os 3 esperados, para detetar campos a mais
#define VALOR_MIN 0
#define VALOR_MAX 1023

#define FICHEIRO_SENSORES "sensores.csv"
#define CABECALHO_SENSORES "Nome,ganho,desvio,tMin,tMax"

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

// Procura um sensor pelo identificador.
// Devolve um ponteiro para a sua ficha, ou NULL se não for encontrado.
const Sensor *procurar_sensor(const Sensor sensores[], int num_sensores, const char *id)
{
    for (int s = 0; s < num_sensores; s++) {
        if (strcmp(id, sensores[s].id) == 0) {
            return &sensores[s];
        }
    }
    return NULL;
}

// Converte o valor lido em temperatura, com a calibração do sensor.
double converter_temperatura(const Sensor *sensor, int valor)
{
    return sensor->ganho * valor / VALOR_MAX + sensor->desvio;
}

// Indica se a leitura é válida: valor bruto entre 0 e 1023 e
// temperatura dentro da gama de funcionamento do sensor que a produziu.
int leitura_valida(const Sensor *sensor, int valor, double temperatura)
{
    return valor >= VALOR_MIN && valor <= VALOR_MAX
        && temperatura >= sensor->temp_min && temperatura <= sensor->temp_max;
}

// Remove quebras de linha (\r e \n) no fim de uma string.
static void remover_fim_linha(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

// Converte um texto num double. Devolve 1 em caso de sucesso ou 0 se inválido.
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

// Analisa uma linha CSV de configuração de sensor (Nome,ganho,desvio,tMin,tMax).
// Devolve 1 se válida e preenche *out, ou 0 se mal formatada.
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

// Carrega sensores de sensores.csv.
// Devolve o número de sensores carregados (> 0), ou -1 em caso de erro fatal.
int carregar_sensores(const char *nome_ficheiro, Sensor **sensores, int *num_sensores)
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
    *num_sensores = 0;

    int num_linha = 1;      // o cabeçalho já foi lido
    int tem_dados = 0;
    int count = 0;
    int capacidade = 0;

    while (fgets(linha, sizeof(linha), fp) != NULL) {
        num_linha++;
        remover_fim_linha(linha);
        if (linha[0] == '\0') continue;
        tem_dados = 1;

        Sensor s;
        if (!parse_linha_sensor(linha, &s)) {
            fprintf(stderr, "Aviso: linha %d mal formatada em %s\n", num_linha, nome_ficheiro);
            continue;
        }

        if (count == capacidade) {
            if (capacidade > INT_MAX / 2) {
                fprintf(stderr, "Erro: memória insuficiente\n");
                free(*sensores); *sensores = NULL; fclose(fp); return -1;
            }
            int nova_capacidade = capacidade == 0 ? 4 : capacidade * 2;
            Sensor *temporario = realloc(*sensores, (size_t)nova_capacidade * sizeof(Sensor));
            if (temporario == NULL) {
                fprintf(stderr, "Erro: memória insuficiente\n");
                free(*sensores); *sensores = NULL; fclose(fp); return -1;
            }
            *sensores = temporario;
            capacidade = nova_capacidade;
        }
        (*sensores)[count++] = s;
    }

    fclose(fp);
    if (!tem_dados || count == 0) {
        fprintf(stderr, "Erro: ficheiro %s não contém sensores válidos\n", nome_ficheiro);
        free(*sensores); *sensores = NULL;
        return -1;
    }
    *num_sensores = count;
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

// Resultado da análise de uma linha da entrada.
typedef enum {
    LINHA_VAZIA,
    LINHA_FIM,
    LINHA_INVALIDA,
    SENSOR_DESCONHECIDO,
    LINHA_DUPLICADA,
    LEITURA_FORA_DA_GAMA,
    LEITURA_ACEITE
} Resultado;
// Separa a linha em campos (um ou mais espaços ou tabulações).
// Guarda no máximo "max" campos e devolve o número de campos guardados.
int separar_campos(char linha[], char *campos[], int max)
{
    int n = 0;
    char *campo = strtok(linha, " \t\r\n");

    while (campo != NULL && n < max) {
        campos[n] = campo;
        n++;
        campo = strtok(NULL, " \t\r\n");
    }

    return n;
}

// Converte um texto num inteiro. Devolve 0 se o texto não for um inteiro.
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

// Uma linha é duplicada se tiver o mesmo sensor e instante de uma leitura anterior.
int leitura_duplicada(const Leitura leituras[], int n, const Sensor *sensor, int instante)
{
    for (int i = 0; i < n; i++) {
        if (leituras[i].sensor == sensor && leituras[i].instante == instante) {
            return 1;
        }
    }
    return 0;
}
// Analisa uma linha já lida e, se for uma leitura, preenche *nova.
// Verifica o sensor antes de validar a estrutura completa da linha.
Resultado analisar_linha(char linha[], int cortada,
                         const Sensor sensores[], int num_sensores,
                         const Leitura leituras[], int n, Leitura *nova)
{
    char *campos[MAX_CAMPOS];
    int num_campos = separar_campos(linha, campos, MAX_CAMPOS);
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

// Lê uma linha completa. Devolve 0 no fim da entrada.
// Se a linha não couber no array, descarta o resto e assinala em *cortada.
int ler_linha(char linha[], int tamanho, int *cortada)
{
    *cortada = 0;

    if (fgets(linha, tamanho, stdin) == NULL) {
        return 0;
    }

    if (strchr(linha, '\n') == NULL) {
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {
            if (c != '\r') {
                *cortada = 1;
            }
        }
    }

    return 1;
}

// Lê as linhas até "FIM", ao fim da entrada ou ao limite de leituras,
// e escreve a resposta a cada linha.
int ler_leituras(const Sensor sensores[], int num_sensores, Leitura leituras[], int max)
{
    char linha[TAM_LINHA];
    int cortada;
    int n = 0;

    while (n < max && ler_linha(linha, sizeof(linha), &cortada)) {
        Leitura nova;
        Resultado r = analisar_linha(linha, cortada, sensores, num_sensores, leituras, n, &nova);

        if (r == LINHA_FIM) {
            break;
        }

        switch (r) {
        case LINHA_INVALIDA:
            printf("Linha inválida\n");
            break;
        case SENSOR_DESCONHECIDO:
            printf("Sensor desconhecido\n");
            break;
        case LINHA_DUPLICADA:
            printf("Linha duplicada\n");
            break;
        case LEITURA_FORA_DA_GAMA:
            printf("Valor fora da gama\n");
            break;
        case LEITURA_ACEITE:
            printf("%.2f\n", nova.temperatura);
            break;
        default:            // LINHA_VAZIA: ignorada
            break;
        }

        if (r == LEITURA_ACEITE || r == LEITURA_FORA_DA_GAMA) {
            leituras[n] = nova;
            n++;
        }
    }

    return n;
}
void mostrar_leituras(const Leitura leituras[], int n)
{
    printf("\nLeituras registadas (sensor instante: valor -> temperatura):\n");

    for (int i = 0; i < n; i++) {
        if (leituras[i].valida) {
            printf("%s %d: %3d -> %6.2f\n",
                   leituras[i].sensor->id,
                   leituras[i].instante,
                   leituras[i].valor,
                   leituras[i].temperatura);
        }
    }
}

// ---------------------------------------------------------------------------
// Estatísticas
// ---------------------------------------------------------------------------

typedef struct {
    int n;              // número de leituras válidas do sensor
    double minima;
    double maxima;
    double media;
    double desvio_padrao;
} Estatisticas;

int conta_para_sensor(const Leitura *leitura, const Sensor *sensor)
{
    return leitura->sensor == sensor && leitura->valida;
}

int calcular_estatisticas(const Leitura leituras[], int n, const Sensor *sensor,
                          Estatisticas *est)
{
    double soma = 0.0;

    est->n = 0;

    for (int i = 0; i < n; i++) {
        if (!conta_para_sensor(&leituras[i], sensor)) {
            continue;
        }

        double t = leituras[i].temperatura;

        if (est->n == 0 || t < est->minima) {
            est->minima = t;
        }
        if (est->n == 0 || t > est->maxima) {
            est->maxima = t;
        }
        soma += t;
        est->n++;
    }

    if (est->n == 0) {
        return 0;
    }

    est->media = soma / est->n;

    double soma_quadrados = 0.0;

    for (int i = 0; i < n; i++) {
        if (conta_para_sensor(&leituras[i], sensor)) {
            double d = leituras[i].temperatura - est->media;
            soma_quadrados += d * d;
        }
    }

    est->desvio_padrao = sqrt(soma_quadrados / est->n);

    return est->n;
}
void mostrar_estatisticas(const Leitura leituras[], int n, const Sensor *sensor)
{
    Estatisticas est;

    if (calcular_estatisticas(leituras, n, sensor, &est) == 0) {
        return;
    }

    printf("\nSensor %s\n", sensor->id);
    printf("Número de valores lidos: %d\n", est.n);
    printf("Temperatura mínima:%10.2f\n", est.minima);
    printf("Temperatura máxima:%10.2f\n", est.maxima);
    printf("Temperatura média:%11.2f\n", est.media);
    printf("Desvio-padrão:%15.2f\n", est.desvio_padrao);
}

int main(void)
{
    Sensor *sensores = NULL;
    int num_sensores = 0;
    if (carregar_sensores(FICHEIRO_SENSORES, &sensores, &num_sensores) <= 0) return 1;

    Leitura leituras[MAX_LEITURAS];
    int n = ler_leituras(sensores, num_sensores, leituras, MAX_LEITURAS);
    mostrar_leituras(leituras, n);
    for (int s = 0; s < num_sensores; s++) mostrar_estatisticas(leituras, n, &sensores[s]);

    free(sensores);
    return 0;
}