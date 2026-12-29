package tests.bench.embedding;

import haxe.io.Path;
import tools.Options;
import tools.Util.*;
using StringTools;

/** Run measure.c in a fresh process for each sample. */
class Compare {
    static final columns = ["compile_ms", "first_ms", "heap_bytes", "apply_ms", "lookup_ms"];

    static function median(values:Array<Float>):Float {
        values.sort(Reflect.compare);
        var mid = Std.int(values.length / 2);
        return values.length % 2 == 0 ? (values[mid - 1] + values[mid]) / 2 : values[mid];
    }

    static function measure(args:Array<String>) {
        var opt = new Options(args, [], ["runs", "csv"], args.length);
        var runs = opt.integer("runs", 21);
        require(runs > 0 && opt.has("csv") && opt.rest.length > 0,
            "Usage: Compare --csv FILE [--runs N] PROGRAM ...");
        var programs = opt.rest.map(binary);
        var samples = new Map<String, Array<Array<Float>>>();
        for (path in programs) {
            var name = Path.withoutDirectory(path);
            require(!samples.exists(name) && !~/[",\r\n]/.match(name), "Invalid or duplicate engine name " + name);
            samples[name] = [];
        }

        var header = columns.join(",") + ",checksum";
        var csv = ["engine,run," + header];
        // Round zero warms up the executables. Rotate the starting engine each round.
        for (round in 0...runs + 1) {
            for (i in 0...programs.length) {
                var path = programs[(i + round + programs.length - 1) % programs.length];
                var name = Path.withoutDirectory(path);
                var rows = lines(checked([path], "tests/bench/embedding", null, 30));
                require(rows.length == 2 && rows[0] == header, "Unexpected CSV from " + name);
                var fields = rows[1].split(",");
                require(fields.pop() == "15000250000" && fields.length == columns.length, "Bad result from " + name);
                var values = fields.map(Std.parseFloat);
                for (value in values) require(Math.isFinite(value), "Bad measurement from " + name);
                if (round == 0) continue;
                samples[name].push(values);
                csv.push('$name,$round,' + rows[1]);
            }
        }
        save(opt.get("csv"), csv.join("\n") + "\n");
        for (path in programs) {
            var name = Path.withoutDirectory(path);
            var summary = [for (i in 0...columns.length)
                columns[i] + "=" + median([for (row in samples[name]) row[i]])];
            Sys.println(name + " " + summary.join(" "));
        }
    }

    static function main() cli(measure);
}
