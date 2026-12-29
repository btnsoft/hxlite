/* Build step, not part of the library: turns Haxe sources into C byte arrays.
 *
 *   embed OUTPUT ROOT FILE...
 *
 * The files are named below ROOT and have to be sorted, because std_source in stdlib.c looks them
 * up by halves. The file that includes OUTPUT defines StdFile first. */
#include <stdio.h>
#include <string.h>

/* Writes one file as "static const unsigned char file_<index>[]" with a zero behind its bytes. */
static int write_array(FILE *out, const char *root, const char *name, int index) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", root, name);
    FILE *in = fopen(path, "rb");
    if (!in) {
        fprintf(stderr, "embed: cannot read %s\n", path);
        return 1;
    }
    fprintf(out, "static const unsigned char file_%d[] = {", index);
    long count = 0;
    for (int byte; (byte = fgetc(in)) != EOF; count++)
        fprintf(out, "%s%d,", count % 24 ? "" : "\n", byte);
    fputs("0};\n", out);
    fclose(in);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3)
        return 2;
    const char *root = argv[2];
    char **names = argv + 3;
    int count = argc - 3;

    FILE *out = fopen(argv[1], "wb");
    if (!out)
        return 1;
    int failed = 0;
    for (int i = 0; i < count && !failed; i++) {
        if (i > 0 && strcmp(names[i - 1], names[i]) >= 0) {
            fprintf(stderr, "embed: %s is not in order\n", names[i]);
            failed = 1;
        } else {
            failed = write_array(out, root, names[i], i);
        }
    }
    fputs("static const StdFile std_files[] = {\n", out);
    for (int i = 0; i < count; i++)
        fprintf(out, "    {\"%s\", file_%d, sizeof file_%d - 1},\n", names[i], i, i);
    fputs("};\n", out);
    if (fclose(out))
        failed = 1;
    return failed;
}
