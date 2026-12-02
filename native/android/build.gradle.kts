allprojects {
    repositories {
        google()
        mavenCentral()
    }
}

val flutterBuildDirectory = rootProject.layout.projectDirectory.dir("../build")
rootProject.layout.buildDirectory.set(flutterBuildDirectory)
subprojects {
    layout.buildDirectory.set(flutterBuildDirectory.dir(name))
}
subprojects {
    evaluationDependsOn(":app")
}

tasks.register<Delete>("clean") {
    delete(rootProject.layout.buildDirectory)
}
