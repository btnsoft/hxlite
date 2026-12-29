class Main {
    static function main() {
        #if (haxe_ver >= 4.3)
        Sys.println(42);
        #else
        Sys.println(0);
        #end
    }
}
