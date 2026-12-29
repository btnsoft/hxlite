package tools;

/** A command declares its flags, value options and optional positional arguments. */
class Options {
    final options:Map<String,Array<String>> = [];
    public final rest:Array<String> = [];

    public function new(args:Array<String>, flags:Array<String>, keys:Array<String>, maxArgs = 0) {
        var i = 0;
        while (i < args.length) {
            var arg = args[i++];
            if (!arg.startsWith("--")) {
                require(rest.length < maxArgs, "Unexpected argument " + arg);
                rest.push(arg);
                continue;
            }
            var eq = arg.indexOf("=");
            var key = arg.substring(2, eq == -1 ? arg.length : eq);
            var value = "";
            if (keys.contains(key)) {
                if (eq >= 0) value = arg.substr(eq+1);
                else {
                    require(i < args.length && !args[i].startsWith("--"), "Missing value for --" + key);
                    value = args[i++];
                }
            } else require(eq < 0 && flags.contains(key), "Unknown option " + arg);
            if (!has(key)) options[key] = [];
            options[key].push(value);
        }
    }
    public function has(k:String):Bool return options.exists(k);
    public function all(k:String):Array<String> return options[k] ?? [];
    public function get(k:String, ?fallback:String):String return has(k) ? options[k][options[k].length-1] : fallback;
    public function integer(k:String, fallback:Int):Int {
        if (!has(k)) return fallback;
        var s = get(k);
        require(~/^-?[0-9]+$/.match(s) && Std.parseInt(s)!=null, "Expected an integer for --"+k);
        return Std.parseInt(s);
    }
    public function choose(k:String, fallback:String, values:Array<String>):String {
        var v = get(k,fallback);
        require(values.contains(v), "Expected --" + k + " " + values.join("|"));
        return v;
    }
    public function exclusive(keys:Array<String>, required = false) {
        var n = keys.filter(has).length;
        require(n <= 1 && (!required || n == 1), "Choose " + (required ? "one" : "at most one") + " of --" + keys.join(", --"));
    }
}
