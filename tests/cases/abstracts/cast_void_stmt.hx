class Main {
    static function op():Void Sys.println("called");
    static function main() {
        inline function unused():Int return cast op();
        inline function side():Int return cast op();
        cast op();
        side();
    }
}
