class Main {
    static var state = "ready";

    static function main() {
        static var here = state;
        static var there = new Later().snapshot;
        Sys.println(here);
        Sys.println(there);
        Sys.println(state);
        Sys.println(Later.state);
    }
}
class Later {
    public static var state = "later";
    public var snapshot:String;

    public function new() {
        snapshot = state;
    }
}
