cmake_minimum_required(VERSION 3.13)
project(WordCount C)
add_application(WordCount wordcount.c RESOURCES wordcount.r CREATOR "EnWc" ICON icon.png OPENS TEXT)
