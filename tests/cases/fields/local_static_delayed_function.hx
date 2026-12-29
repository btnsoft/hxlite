class Main {
    static dynamic function read() return Later.state;
    static final callback = () -> Later.state;

    static function main() {
        static var snapshot = Later.state;
        Sys.println(snapshot);
        Sys.println(read());
        Sys.println(callback());
    }
}
class Later {
    public static var state = "ready";
}
