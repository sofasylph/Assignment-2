/*
 * frpc.c  — Two-Process Reverse-Polish Calculator (CSIT-206 / Assignment #2)
 *
 * ▸ A single program that forks into:
 *       • BACKEND  – does all RPN evaluation
 *       • FRONTEND – handles I/O and user interaction
 * ▸ Uses the provided communications library (commlib.a / commlib.h)
 * ▸ Retains full functionality from Assignment #1
 * ▸ Supports -i <inFile>  and -o <outFile>  just like before
 * ▸ Prints answers with 3-decimal precision or error messages
 */

 #include <ctype.h>
 #include <fcntl.h>
 #include <math.h>
 #include <signal.h>
 #include <stdio.h>
 #include <stdlib.h>
 #include <string.h>
 #include <sys/stat.h>
 #include <sys/types.h>
 #include <sys/wait.h>
 #include <unistd.h>
 
 #include "commlib.h"        /* ⇦ assignment-supplied communications API */
 
 /* ──────────────────  RPN stack and evaluator (unchanged from A#1) ────────────────── */
 
 #define MAX_STACK_CAPACITY 1000
 static double stack[MAX_STACK_CAPACITY];
 static int    stack_index = 0;
 
 static int  g_errorFlag        = 0;
 static char g_errorMessage[256] = "";
 
 static void push(double v)
 {
     if (stack_index < MAX_STACK_CAPACITY)
         stack[stack_index++] = v;
     else {
         g_errorFlag = 1;
         strcpy(g_errorMessage, "Stack overflow");
     }
 }
 
 static double pop(void)
 {
     if (stack_index > 0)
         return stack[--stack_index];
 
     g_errorFlag = 1;
     strcpy(g_errorMessage, "Stack underflow");
     return 0.0;
 }
 
 static void process_token(const char *tok)
 {
     if (g_errorFlag) return;
 
     if (isdigit(tok[0]) || (tok[0] == '-' && isdigit(tok[1]))) {
         push(atof(tok));
     } else if (!strcmp(tok, "+")) {
         if (stack_index >= 2) { double b=pop(), a=pop(); push(a+b); }
         else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for '+'"); }
     } else if (!strcmp(tok, "-")) {
         if (stack_index >= 2) { double b=pop(), a=pop(); push(a-b); }
         else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for '-'"); }
     } else if (!strcmp(tok, "*")) {
         if (stack_index >= 2) { double b=pop(), a=pop(); push(a*b); }
         else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for '*'"); }
     } else if (!strcmp(tok, "/")) {
         if (stack_index >= 2) {
             double b=pop(), a=pop();
             if (b==0.0){ g_errorFlag=1; strcpy(g_errorMessage,"Division by zero"); }
             else push(a/b);
         } else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for '/'"); }
     } else if (!strcmp(tok,"sin")) {
         if (stack_index>=1) push(sin(pop()));
         else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for 'sin'"); }
     } else if (!strcmp(tok,"cos")) {
         if (stack_index>=1) push(cos(pop()));
         else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for 'cos'"); }
     } else if (!strcmp(tok,"tan")) {
         if (stack_index>=1) push(tan(pop()));
         else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for 'tan'"); }
     } else if (!strcmp(tok,"exp")) {
         if (stack_index>=1) push(exp(pop()));
         else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for 'exp'"); }
     } else if (!strcmp(tok,"ln")) {
         if (stack_index>=1) {
             double a=pop(); if (a<=0){g_errorFlag=1;strcpy(g_errorMessage,"Log of non-positive");}
             else push(log(a));
         } else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for 'ln'"); }
     } else if (!strcmp(tok,"log")) {
         if (stack_index>=1) {
             double a=pop(); if (a<=0){g_errorFlag=1;strcpy(g_errorMessage,"Log of non-positive");}
             else push(log10(a));
         } else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for 'log'"); }
     } else if (!strcmp(tok,"pow")) {
         if (stack_index>=2){ double b=pop(),a=pop(); push(pow(a,b)); }
         else { g_errorFlag=1; strcpy(g_errorMessage,"Not enough operands for 'pow'"); }
     } else {
         g_errorFlag=1;
         snprintf(g_errorMessage,sizeof(g_errorMessage),"Unknown command '%s'",tok);
     }
 }
 
 static void evaluate_line(const char *line,char *out,size_t outSz)
 {
     stack_index=0; g_errorFlag=0; g_errorMessage[0]='\0';
 
     char buf[1024]; strncpy(buf,line,sizeof(buf)); buf[sizeof(buf)-1]='\0';
 
     for(char *tok=strtok(buf," \t\r\n"); tok; tok=strtok(NULL," \t\r\n"))
         process_token(tok);
 
     if (g_errorFlag) { snprintf(out,outSz,"ERROR: %s\n",g_errorMessage); return; }
     if (stack_index==0){ snprintf(out,outSz,"ERROR: No result available\n"); return; }
 
     snprintf(out,outSz,"ANSWER: %.3f\n",stack[stack_index-1]);
 }
 
 /* ────────────────────────────────  MAIN  ───────────────────────────────── */
 
 #define SENTINEL "__quit__"
 
 static void backend_loop(void)
 {
     if (backend_setup()<0){ perror("backend_setup"); exit(1); }
 
     char buf[2048], result[256];
     for (;;){
         int n=backend_receive_from_frontend(buf,sizeof(buf)-1);
         if (n<=0) break;
         buf[n]='\0';
         if (!strcmp(buf,SENTINEL)) break;
 
         evaluate_line(buf,result,sizeof(result));
         backend_send_to_frontend(result,(int)strlen(result));
     }
     backend_close();
     exit(0);
 }
 
 static void frontend_loop(int fd_in,int fd_out,pid_t backend_pid)
 {
     if (frontend_setup()<0){ perror("frontend_setup"); kill(backend_pid,SIGKILL); exit(1); }
 
     const size_t B=4096;
     char rBuf[B], line[2048], result[256];
     int  lpos=0; ssize_t nRead;
 
     while ((nRead=read(fd_in,rBuf,B))>0){
         for(ssize_t i=0;i<nRead;i++){
             char c=rBuf[i];
             if (c=='\n'){
                 line[lpos]='\0';
 
                 /* echo original line */
                 dprintf(fd_out,"%s\n",line);
 
                 /* send to backend and receive result */
                 frontend_send_to_backend(line,(int)strlen(line));
                 int n=frontend_receive_from_backend(result,sizeof(result)-1);
                 result[n]='\0';
 
                 write(fd_out,result,strlen(result));
                 lpos=0;
             } else if (lpos<(int)sizeof(line)-1){
                 line[lpos++]=c;
             }
         }
     }
     if (lpos>0){                       /* handle last line if no trailing '\n' */
         line[lpos]='\0';
         dprintf(fd_out,"%s\n",line);
         frontend_send_to_backend(line,(int)strlen(line));
         int n=frontend_receive_from_backend(result,sizeof(result)-1);
         result[n]='\0';
         write(fd_out,result,strlen(result));
     }
 
     /* Tell backend we're done */
     frontend_send_to_backend(SENTINEL,(int)strlen(SENTINEL));
     frontend_close();
 
     /* Wait for child to finish to avoid zombies */
     waitpid(backend_pid,NULL,0);
 }
 
 int main(int argc,char *argv[])
 {
     int fd_in=STDIN_FILENO, fd_out=STDOUT_FILENO;
 
     /* ─── argument parsing (-i / -o) ─── */
     for(int i=1;i<argc;i++){
         if (!strcmp(argv[i],"-i") && i+1<argc){
             fd_in=open(argv[++i],O_RDONLY);
             if (fd_in<0){ perror("open input"); return 1; }
         } else if (!strcmp(argv[i],"-o") && i+1<argc){
             fd_out=open(argv[++i],O_WRONLY|O_CREAT|O_TRUNC,0666);
             if (fd_out<0){ perror("open output"); return 1; }
         } else {
             fprintf(stderr,"Usage: %s [-i file] [-o file]\n",argv[0]);
             return 1;
         }
     }
 
     /* ─── fork into BACKEND (child) and FRONTEND (parent) ─── */
     pid_t pid=fork();
     if (pid<0){ perror("fork"); return 1; }
     if (pid==0){ backend_loop(); }            /* child never returns */
 
 
     if (pid == 0) {backend_loop();}
     usleep(100000);
     frontend_loop(fd_in, fd_out, pid);

     if (fd_in!=STDIN_FILENO)  close(fd_in);
     if (fd_out!=STDOUT_FILENO) close(fd_out);
     return 0;
 }
 