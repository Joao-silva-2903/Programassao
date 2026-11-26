#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LEITURAS 20
#define TAM_LINHA 100
#define MAX_CAMPOS 4        // um a mais do que os 3 esperados, para detetar campos a mais
#define VALOR_MIN 0
#define VALOR_MAX 1023

// ---------------------------------------------------------------------------
// Sensores
// ---------------------------------------------------------------------------

// Ficha de um sensor: toda a informação de um sensor num único elemento.
typedef struct {
    const char *id;
    double ganho;
    double desvio;
    double temp_min;    // gama de funcionamento (°C)
    double temp_max;
} Sensor;

// Sensores conhecidos: único ponto a alterar para mudar ou acrescentar sensores.
static const Sensor SENSORES[] = {
    // id       ganho   desvio  t_min   t_max
    {"TEMP1",   260.0,  -20.0,  -10.0,  190.0},
    {"TEMP2",   250.0,  -15.0,    0.0,  150.0},
    {"TEMP3",   240.0,  -10.0,  -10.0,  100.0},
};
#define NUM_SENSORES ((int)(sizeof(SENSORES) / sizeof(SENSORES[0])))

// Procura um sensor pelo identificador.
// Devolve um ponteiro para a sua ficha, ou NULL se não for encontrado.
const Sensor *procurar_sensor(const char *id)
{
    for (int s = 0; s < NUM_SENSORES; s++) {
        if (strcmp(id, SENSORES[s].id) == 0) {
            return &SENSORES[s];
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
// Não lê do teclado nem escreve no ecrã: só devolve o resultado.
Resultado analisar_linha(char linha[], int cortada,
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

    if (cortada || num_campos != 3
        || !texto_para_inteiro(campos[1], &instante)
        || !texto_para_inteiro(campos[2], &valor)) {
        return LINHA_INVALIDA;
    }

    const Sensor *sensor = procurar_sensor(campos[0]);

    if (sensor == NULL) {
        return SENSOR_DESCONHECIDO;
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

// ---------------------------------------------------------------------------
// Entrada e saída
// ---------------------------------------------------------------------------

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
// Devolve o número de leituras guardadas (incluindo as fora da gama,
// que também contam para o limite).
int ler_leituras(Leitura leituras[], int max)
{
    char linha[TAM_LINHA];
    int cortada;
    int n = 0;

    while (n < max && ler_linha(linha, sizeof(linha), &cortada)) {
        Leitura nova;
        Resultado r = analisar_linha(linha, cortada, leituras, n, &nova);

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

// Indica se a leitura conta para as estatísticas do sensor dado.
int conta_para_sensor(const Leitura *leitura, const Sensor *sensor)
{
    return leitura->sensor == sensor && leitura->valida;
}

// Calcula as estatísticas das leituras válidas de um sensor.
// Devolve o número de leituras usadas (0 se o sensor não tiver leituras válidas).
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

    // Desvio-padrão populacional (divide por n), como nos exemplos do enunciado.
    est->desvio_padrao = sqrt(soma_quadrados / est->n);

    return est->n;
}

// Mostra as estatísticas de um sensor. Um sensor sem leituras válidas não é apresentado.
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
    Leitura leituras[MAX_LEITURAS];

    int n = ler_leituras(leituras, MAX_LEITURAS);

    mostrar_leituras(leituras, n);

    for (int s = 0; s < NUM_SENSORES; s++) {
        mostrar_estatisticas(leituras, n, &SENSORES[s]);
    }

    return 0;
}
