class Main {
    static var field = mark("class");

    static function mark(name:String) {
        Sys.print(name + " ");
        return name;
    }

    public function new() {
        static var created = mark("ctor");
    }

    function call() {
        static var member = mark("instance");
    }

    static function __init__() {
        static var start = mark("init");
    }

    static function main() {
        static var run = mark("main");
        new Main().call();
        Sys.println("done");
    }
}
