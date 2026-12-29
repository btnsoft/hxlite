class Main {
    static function main() {
        try {
            throw "oops";
        } catch (s:String) {
            Sys.println(s);
        }
    }
}
