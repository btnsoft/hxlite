class Main {
    static var value(default, set):Dynamic;
    static function set_value(input:String = "none") return value = input;
    static function main() Sys.println(set_value(17));
}
