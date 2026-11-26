#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LEITURAS 20
#define TAM_LINHA 100
#define VALOR_MIN 0
#define VALOR_MAX 1023
#define TEMP_MIN (-10.0)
#define TEMP_MAX 190.0

typedef struct {
    const char *id;
    double ganho;
    double desvio;
} Sensor;

// Calibração: único ponto a alterar para mudar ou acrescentar sensores.
static const Sensor SENSORES[] = {
    {"TEMP1", 260.0, -20.0},
    {"TEMP2", 250.0, -15.0},
    {"TEMP3", 240.0, -10.0},
};
#define NUM_SENSORES ((int)(sizeof(SENSORES) / sizeof(SENSORES[0])))

typedef struct {
    int sensor;         // índice na tabela SENSORES
    int instante;
    int valor;
    double temperatura;
    int valida;         // 0 se estiver fora da gama
} Leitura;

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

// Separa a linha em campos (espaços ou tabulações).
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

// Devolve o índice do sensor na tabela, ou -1 se for desconhecido.
int procurar_sensor(const char *id)
{
    for (int s = 0; s < NUM_SENSORES; s++) {
        if (strcmp(id, SENSORES[s].id) == 0) {
            return s;
        }
    }
    return -1;
}

int leitura_duplicada(const Leitura leituras[], int n, int sensor, int instante)
{
    for (int i = 0; i < n; i++) {
        if (leituras[i].sensor == sensor && leituras[i].instante == instante) {
            return 1;
        }
    }
    return 0;
}

double converter_temperatura(int sensor, int valor)
{
    return SENSORES[sensor].ganho * valor / VALOR_MAX + SENSORES[sensor].desvio;
}

int dentro_da_gama(int valor, double temperatura)
{
    return valor >= VALOR_MIN && valor <= VALOR_MAX
        && temperatura >= TEMP_MIN && temperatura <= TEMP_MAX;
}

// Lê as linhas até "FIM", ao fim da entrada ou ao limite de leituras.
// Devolve o número de leituras guardadas (incluindo as fora da gama).
int ler_leituras(Leitura leituras[], int max)
{
    char linha[TAM_LINHA];
    char *campos[4];    // 4 para detetar campos a mais
    int cortada;
    int n = 0;

    while (n < max && ler_linha(linha, sizeof(linha), &cortada)) {
        int num_campos = separar_campos(linha, campos, 4);
        int instante, valor;

        if (num_campos == 0 && !cortada) {
            continue;   // linha em branco
        }

        if (num_campos == 1 && !cortada && strcmp(campos[0], "FIM") == 0) {
            break;
        }

        if (cortada || num_campos != 3
            || !texto_para_inteiro(campos[1], &instante)
            || !texto_para_inteiro(campos[2], &valor)) {
            printf("Linha inválida\n");
            continue;
        }

        int sensor = procurar_sensor(campos[0]);

        if (sensor == -1) {
            printf("Sensor desconhecido\n");
            continue;
        }

        if (leitura_duplicada(leituras, n, sensor, instante)) {
            printf("Linha duplicada\n");
            continue;
        }

        Leitura nova;
        nova.sensor = sensor;
        nova.instante = instante;
        nova.valor = valor;
        nova.temperatura = converter_temperatura(sensor, valor);
        nova.valida = dentro_da_gama(valor, nova.temperatura);

        if (nova.valida) {
            printf("%.2f\n", nova.temperatura);
        } else {
            printf("Valor fora da gama\n");
        }

        leituras[n] = nova;
        n++;
    }

    return n;
}

void mostrar_leituras(const Leitura leituras[], int n)
{
    printf("\nLeituras registadas (sensor instante: valor -> temperatura):\n");

    for (int i = 0; i < n; i++) {
        if (leituras[i].valida) {
            printf("%s %d: %3d -> %6.2f\n",
                   SENSORES[leituras[i].sensor].id,
                   leituras[i].instante,
                   leituras[i].valor,
                   leituras[i].temperatura);
        }
    }
}

// Calcula e mostra as estatísticas de um sensor.
// Um sensor sem leituras válidas não é apresentado.
void mostrar_estatisticas(const Leitura leituras[], int n, int sensor)
{
    int k = 0;
    int i_min = -1;
    int i_max = -1;
    double soma = 0.0;

    for (int i = 0; i < n; i++) {
        if (leituras[i].sensor != sensor || !leituras[i].valida) {
            continue;
        }

        double t = leituras[i].temperatura;
        soma += t;
        k++;

        // Em caso de empate fica a primeira ocorrência.
        if (i_min == -1 || t < leituras[i_min].temperatura) {
            i_min = i;
        }
        if (i_max == -1 || t > leituras[i_max].temperatura) {
            i_max = i;
        }
    }

    if (k == 0) {
        return;
    }

    double media = soma / k;
    double soma_quadrados = 0.0;

    for (int i = 0; i < n; i++) {
        if (leituras[i].sensor == sensor && leituras[i].valida) {
            double d = leituras[i].temperatura - media;
            soma_quadrados += d * d;
        }
    }

    printf("\nSensor %s\n", SENSORES[sensor].id);
    printf("Número de valores lidos: %d\n", k);
    printf("Temperatura mínima:%10.2f (instante %d)\n",
           leituras[i_min].temperatura, leituras[i_min].instante);
    printf("Temperatura máxima:%10.2f (instante %d)\n",
           leituras[i_max].temperatura, leituras[i_max].instante);
    printf("Temperatura média:%11.2f\n", media);
    printf("Desvio-padrão:%15.2f\n", sqrt(soma_quadrados / k));
}

int main(void)
{
    Leitura leituras[MAX_LEITURAS];

    int n = ler_leituras(leituras, MAX_LEITURAS);

    mostrar_leituras(leituras, n);

    for (int s = 0; s < NUM_SENSORES; s++) {
        mostrar_estatisticas(leituras, n, s);
    }

    return 0;
}
