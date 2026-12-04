#include <stdio.h>    // Стандартный ввод-вывод: 						 printf, fprintf, fopen, fclose, fgets, fread, sscanf, snprintf
#include <stdlib.h>   // Управление памятью и преобразование типов:		 realloc, free, atoi
#include <string.h>   // Работа со строками:							 strcmp, strncmp, strchr
#include <dirent.h>   // Работа с директориями (чтение каталога /proc):  opendir, readdir, closedir, struct dirent
#include <unistd.h>   // Системные вызовы: 								 sleep
#include <signal.h>   // Обработка сигналов (перехват Ctrl+C):			 signal, SIGINT

// Структура процесса
typedef struct Process {
	int pid, parent, mem;
	char state;
	char name[256], command[256];
} Process;

// Отлов сигнала stop
int stop_flag = 0;
void handle_sigint(int sig) { (void)sig; stop_flag = 1; }

// Функция для вывода дерева процессов
void print_tree(Process *p, int count, int parent_pid, char *prefix) {
	// Подсчет общего количества дочерних процессов у текущего родителя
	int total_children = 0;
	for (int i = 0; i < count; ++i) {
		if (p[i].parent == parent_pid) total_children++;
	}

	int current_child = 0;
	for (int i = 0; i < count; ++i) {
		if (p[i].parent == parent_pid) {
			current_child++;

			printf("%s", prefix);

			const char *branch;
			const char *next_prefix_add;

			// Выбор символов ветвления в зависимости от того, последний ли это потомок
			if (current_child == total_children) {
				branch = "└── ";
				next_prefix_add = "    ";
			} else {
				branch = "├── ";
				next_prefix_add = "│   ";
			}

			printf("%s", branch);

			// Вывод информации о процессе (с пометкой состояния для остановленных и зомби)
			if (p[i].state == 'T' || p[i].state == 'Z') {
				printf("%d %s [%c]\n", p[i].pid, p[i].name, p[i].state);
			} else {
				printf("%d %s\n", p[i].pid, p[i].name);
			}

			// snprintf преобразует все входные данные в одну строку, после чего записывает ее в первый аргумент (next_prefix)
			char next_prefix[512];
			snprintf(next_prefix, sizeof(next_prefix), "%s%s", prefix, next_prefix_add);

			// Рекурсивный вызов для отрисовки дочерних процессов следующего уровня
			print_tree(p, count, p[i].pid, next_prefix);
		}
	}
}

int main(int argc, char const *argv[]) {
	// Переменные для хранения параметров запуска
	const char* states = NULL;
	int filter_pid = -1;
	int tree_mode = 0;
	int live_mode = 0;
	int time_live_mode = 0;

	// Парсинг аргументов командной строки
	for (int i = 1; i < argc; ++i) {
		if (strcmp(argv[i], "-s") == 0) {																			// Фильтр процессов по состояниям
			states = argv[++i];
		} else if (strcmp(argv[i], "-p") == 0) {																	// Показать один процесс по его PID
			filter_pid = atoi(argv[++i]);																			// atoi преобразует ascii-строку в число
		} else if (strcmp(argv[i], "-t") == 0) {																	// Режим древесного вывода
			tree_mode = 1;
		} else if (strcmp(argv[i], "-w") == 0) {																	// Режим вывода в реальном времени
			live_mode = 1;
			time_live_mode = atoi(argv[++i]);
			signal(SIGINT, handle_sigint);
		} else if (strcmp(argv[i], "help") == 0 || strcmp(argv[i], "-h") == 0) { 									// Показ справочной информации
			printf("\nИспользование: ./myps [ПАРАМЕТРЫ]\n\n"
				   "Без параметров   Стандартный вывод всех процессов\n\n"
				   
			       "Параметры:\n"
			       "  -s СОСТОЯНИЯ   Показать только процессы с указанными состояниями (например, -s TZ)\n"
			       "  -p PID         Показать только один конкретный процесс по его ID\n"
			       "  -t             Вывести процессы в виде дерева\n"
			       "  -w N      	 Живой режим: обновлять данные на экране каждые N секунд\n"
			       "  help, -h       Показать эту справку\n\n"
			       "\n"
				   "Колонки:\n"
				   "  PID 		 PID процесса\n"
				   "  PPID 		 PID родителя\n"
				   "  S 		 Состояние\n"
				   "  RSS(KiB)   	 Занимаемая оперативная память в килобайтах\n"
				   "  NAME 		 Имя\n"
				   "  CMD 	    	 Команда, которой процесс был запущен\n"
			       );
			return 0;
		} else {																									// Отработка неизвестных сценариев
			fprintf(stderr, "Неизвестный параметр: %s\n", argv[i]);
			fprintf(stderr, "Используйте './myps help' для просмотра доступных флагов.\n");
			return 2;
		}
	}

	// Основной цикл сбора и вывода данных (выполняется 1 раз или повторяется в живом режиме)
	do {
		DIR *dir = opendir("/proc");																				// Открываем procfs
		if (dir == NULL) {
			fprintf(stderr, "Error: Cannot open /proc\n");
			return 1;
		}

		Process *p_list = NULL;																						// Список процессов
		int count = 0;																								// Количество процессов

		struct dirent *entry;																						// Указатель на текущую запись в каталоге /proc
		while ((entry = readdir(dir)) != NULL) {
			// Пропускаем всё, что не начинается с цифры (не является директорией PID)
			if (entry->d_name[0] < '0' || entry->d_name[0] > '9') continue;

			// Преобразуем имя папки в число и проверяем фильтр по PID
			int pid = atoi(entry->d_name);
			if (filter_pid != -1 && pid != filter_pid) continue;

			// Формируем путь к файлу status и перенаправляем его в стандартный поток ввода
			char path[256];
			snprintf(path, sizeof(path), "/proc/%d/status", pid);
			freopen(path, "r", stdin);

			Process p = {0};
			p.pid = pid;

			// Построчно считываем параметры процесса из файла status
			char line[256];
			while (fgets(line, sizeof(line), stdin)) {
				if (strncmp(line, "Name:", 5) == 0) {
					sscanf(line + 5, "%s", p.name);
				}
				if (strncmp(line, "State:", 6) == 0) {
					sscanf(line + 6, " %c", &p.state);
				}
				if (strncmp(line, "PPid:", 5) == 0) {
					sscanf(line + 5, "%d", &p.parent);
				}
				if (strncmp(line, "VmRSS:", 6) == 0) {
					sscanf(line + 6, "%d", &p.mem);
				}
			}

			// Отсеиваем процесс, если его состояние не подходит под фильтр -s
			if (states != NULL && strchr(states, p.state) == NULL) continue;

			// Расширяем динамический массив и добавляем в него найденный процесс
			Process *temp = realloc(p_list, (count + 1) * sizeof(Process));
			p_list = temp;
			p_list[count++] = p;
		}

		// Если искали конкретный PID и не нашли его — завершаем с ошибкой
		if (filter_pid != -1 && count == 0) {
			fprintf(stderr, "PID %d not found\n", filter_pid);
			free(p_list);
			closedir(dir);
			return 3;
		}

		closedir(dir);

		// Возвращаем стандартный ввод обратно на терминал
		freopen("/dev/tty", "r", stdin);
		
		// Очистка экрана терминала ANSI-кодами перед обновлением в живом режиме
		if (live_mode == 1) {
			printf("\033[H\033[J");
		}

		long total_rss = 0;

		if (tree_mode == 0) {																						// Стандартный табличный вывод
			printf("%-7s %-7s %-2s %-10s %-20s %s\n", "PID", "PPID", "S", "RSS(KiB)", "NAME", "CMD");
			for (int i = 0; i < count; ++i) {
				Process p = p_list[i];
				printf("%-7d %-7d %-2c %-10d %-20.20s %s\n", p.pid, p.parent, p.state, p.mem, p.name, p.name);
				total_rss += p.mem;
			}	
			printf("Total RSS: %ld KiB\n", total_rss);	// Итоговая занятая оперативная память
		} else {																									// Древовидный вывод
			for (int i = 0; i < count; ++i) {
				// Проверяем, есть ли родитель текущего процесса в общем списке
				int had_parent = 0;
				for (int j = 0; j < count; ++j) {
					if (p_list[i].parent == p_list[j].pid) {
						had_parent = 1;
					}
				}

				// Если родителя нет или PPID == 0, считаем процесс корневым и запускаем отрисовку дерева
				if (had_parent == 0 || p_list[i].parent == 0) {
					if (p_list[i].state == 'T' || p_list[i].state == 'Z') {
						printf("%d %s [%c]\n", p_list[i].pid, p_list[i].name, p_list[i].state);
					} else {
						printf("%d %s\n", p_list[i].pid, p_list[i].name);
					}
					print_tree(p_list, count, p_list[i].pid, "");
				}
			}
		}

		// Освобождаем память, выделенную под список процессов
		free(p_list);

		// Посекундная задержка в живом режиме (позволяет быстро прервать ожидание по Ctrl+C)
		if (live_mode == 1) {
			for (int s = 0; s < time_live_mode && stop_flag == 0; s++) {
				sleep(1);
			}
		}	

	} while (live_mode == 1 && stop_flag == 0);

	// Корректное завершение работы после нажатия Ctrl+C
	if (stop_flag == 1) {
		fprintf(stderr, "\nBye \n");
		return 130;
	}

	return 0;
}
