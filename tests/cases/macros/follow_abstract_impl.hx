@:build(Build.inspect())
enum abstract Mode(String) {
    var On = "on";
}

class Main {
    static function main() {
        Sys.println(Mode.On);
    }
}
