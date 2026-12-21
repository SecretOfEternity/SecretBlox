// Written by i18n/make.py from i18n/strings.txt: do not edit, edit strings.txt and run make.py.
// Each English text (the key): ro, es, es-MX, pt, pt-BR, fr, fr-CA (null in a variant: same as es / pt / fr).
package io.github.secretofeternity.secretblox;

final class Lang {
    static final java.util.HashMap<String, String[]> T = new java.util.HashMap<String, String[]>();
    private static void put(String en, String... v) { T.put(en, v); }
    static {
        put("%d days ago", "acum %d zile", "hace %d días", null, "há %d dias", null, "il y a %d jours", null);
        put("%d hours ago", "acum %d ore", "hace %d horas", null, "há %d horas", null, "il y a %d heures", null);
        put("%d minutes ago", "acum %d min", "hace %d minutos", null, "há %d minutos", null, "il y a %d minutes", null);
        put("%d servers with free places", "Servere cu locuri libere: %d", "%d servidores libres", null, "%d servidores com vagas", null, "%d serveurs avec des places", null);
        put("Add", "Adaugă", "Añadir", "Agregar", "Adicionar", null, "Ajouter", null);
        put("Add a game below: paste its Roblox link (or its number), or in Roblox use \"Share\" and pick SecretBlox.", "Adaugă un joc mai jos: lipește linkul lui de Roblox (sau numărul), ori în Roblox folosește \"Distribuie\" și alege SecretBlox.", "Añade un juego abajo: pega su enlace de Roblox (o su número), o en Roblox usa \"Compartir\" y elige SecretBlox.", "Agrega un juego abajo: pega su enlace de Roblox (o su número), o en Roblox usa \"Compartir\" y elige SecretBlox.", "Adiciona um jogo aqui em baixo: cola o link do Roblox (ou o número), ou no Roblox usa \"Partilhar\" e escolhe o SecretBlox.", "Adicione um jogo aqui embaixo: cole o link do Roblox (ou o número), ou no Roblox use \"Compartilhar\" e escolha o SecretBlox.", "Ajoute un jeu ci-dessous : colle son lien Roblox (ou son numéro), ou dans Roblox utilise « Partager » et choisis SecretBlox.", null);
        put("Apply", "Aplică", "Aplicar", null, "Aplicar", null, "Appliquer", null);
        put("As in the game", "Ca în joc", "Como en el juego", null, "Como no jogo", null, "Comme le jeu", null);
        put("Asking for root...", "Cer root...", "Pidiendo root...", null, "A pedir root...", "Pedindo root...", "Demande du root...", null);
        put("Automatic", "Automat", "Automático", null, "Automático", null, "Automatique", null);
        put("Automatic (%s)", "Automat (%s)", "Automático (%s)", null, "Automático (%s)", null, "Automatique (%s)", null);
        put("Balanced", "Echilibrat", "Equilibrado", null, "Equilibrado", null, "Équilibré", null);
        put("Cancel", "Anulează", "Cancelar", null, "Cancelar", null, "Annuler", null);
        put("Close", "Închide", "Cerrar", null, "Fechar", null, "Fermer", null);
        put("Could not write Roblox's FastFlags.", "Nu am putut scrie FastFlag-urile Roblox.", "No he podido escribir las FastFlags de Roblox.", "No pude escribir las FastFlags de Roblox.", "Não consegui escrever as FastFlags do Roblox.", null, "Impossible d'écrire les FastFlags de Roblox.", null);
        put("Detail distance", "Distanță detalii", "Distancia detalle", null, "Distância detalhe", null, "Distance détails", null);
        put("Done. It takes effect the next time Roblox starts (close it from the recent apps).", "Gata. Se aplică la următoarea pornire a Roblox (închide-l din aplicațiile recente).", "Hecho. Vale desde el próximo inicio de Roblox (ciérralo desde las apps recientes).", null, "Feito. Vale a partir do próximo arranque do Roblox (fecha-o nas apps recentes).", "Pronto. Vale a partir da próxima vez que o Roblox abrir (feche-o nos apps recentes).", "C'est fait. Appliqué au prochain lancement de Roblox (ferme-le depuis les apps récentes).", null);
        put("Download the new version", "Descarcă versiunea nouă", "Descargar la versión nueva", null, "Transferir a versão nova", "Baixar a versão nova", "Télécharger la nouvelle version", null);
        put("Every version, newest first. You have %s.", "Toate versiunile, de la cea mai nouă. Tu ai %s.", "Todas las versiones, de la más nueva a la más antigua. Tienes la %s.", null, "Todas as versões, da mais recente para a mais antiga. Tens a %s.", "Todas as versões, da mais recente para a mais antiga. Você tem a %s.", "Toutes les versions, de la plus récente à la plus ancienne. Tu as la %s.", null);
        put("Far (+detail)", "Departe (+detalii)", "Lejos (+detalle)", null, "Longe (+detalhe)", null, "Loin (+détails)", null);
        put("Fewest players", "Cei mai puțini jucători", "Menos jugadores", null, "Menos jogadores", null, "Moins de joueurs", null);
        put("Game %lld", "Joc %lld", "Juego %lld", null, "Jogo %lld", null, "Jeu %lld", null);
        put("Game link or number", "Linkul sau numărul jocului", "Enlace o número del juego", null, "Link ou número do jogo", null, "Lien ou numéro du jeu", null);
        put("General", "General", "General", null, "Geral", null, "Général", null);
        put("Graphics detail", "Detalii grafice", "Detalle gráfico", null, "Detalhe gráfico", null, "Détails", null);
        put("Grass", "Iarbă", "Hierba", "Pasto", "Relva", "Grama", "Herbe", null);
        put("High", "Ridicat", "Alto", null, "Alto", null, "Élevé", null);
        put("Highest", "Maxim", "Máximo", null, "Máximo", null, "Maximum", null);
        put("It needs root (Magisk or KernelSU): Android asks for it when you tap Apply. Only FastFlags allowed by Roblox, and SecretBlox keeps a copy of every value it changes.", "Necesită root (Magisk sau KernelSU): Android îl cere când apeși Aplică. Doar FastFlag-uri permise de Roblox, iar SecretBlox păstrează o copie a fiecărei valori pe care o schimbă.", "Necesita root (Magisk o KernelSU): Android lo pide cuando tocas Aplicar. Solo FastFlags permitidas por Roblox, y SecretBlox guarda una copia de cada valor que cambia.", null, "Precisa de root (Magisk ou KernelSU): o Android pede-o quando tocas em Aplicar. Só FastFlags permitidas pelo Roblox, e o SecretBlox guarda uma cópia de cada valor que muda.", "Precisa de root (Magisk ou KernelSU): o Android pede quando você toca em Aplicar. Só FastFlags permitidas pelo Roblox, e o SecretBlox guarda uma cópia de cada valor que muda.", "Il faut le root (Magisk ou KernelSU) : Android le demande quand tu touches Appliquer. Uniquement des FastFlags autorisées par Roblox, et SecretBlox garde une copie de chaque valeur qu'il change.", null);
        put("Language", "Limbă", "Idioma", null, "Idioma", null, "Langue", null);
        put("Last played: ", "Ultima dată: ", "Última partida: ", null, "Último jogo: ", "Última partida: ", "Dernière partie : ", null);
        put("Last server", "Ultimul server", "Último servidor", null, "Último servidor", null, "Dernier serveur", null);
        put("Leave Roblox alone", "Nu modifica Roblox", "No modificar Roblox", null, "Não modificar o Roblox", null, "Ne pas modifier Roblox", null);
        put("Like the phone", "Ca telefonul", "Como el teléfono", "Como el celular", "Como o telemóvel", "Como o celular", "Comme le téléphone", null);
        put("Looking for servers...", "Caut serverele...", "Buscando servidores...", null, "A procurar servidores...", "Procurando servidores...", "Recherche des serveurs...", null);
        put("Looking for the game...", "Caut jocul...", "Buscando el juego...", null, "A procurar o jogo...", "Procurando o jogo...", "Recherche du jeu...", null);
        put("Low", "Scăzute", "Bajas", null, "Baixas", null, "Basses", null);
        put("Low (+FPS)", "Scăzut (+FPS)", "Bajo (+FPS)", null, "Baixo (+FPS)", null, "Bas (+FPS)", null);
        put("Lowest ping", "Ping minim", "Menor ping", null, "Menor ping", null, "Ping le plus bas", null);
        put("Max performance", "Performanță maximă", "Rendimiento máximo", null, "Desempenho máximo", null, "Performances max", null);
        put("Max quality", "Calitate maximă", "Calidad máxima", null, "Qualidade máxima", null, "Qualité maximale", null);
        put("Medium", "Mediu", "Medio", null, "Médio", null, "Moyen", null);
        put("Most players", "Cei mai mulți jucători", "Más jugadores", null, "Mais jogadores", null, "Plus de joueurs", null);
        put("Near (+FPS)", "Aproape (+FPS)", "Cerca (+FPS)", null, "Perto (+FPS)", null, "Proche (+FPS)", null);
        put("New version: SecretBlox %s!", "Versiune nouă: SecretBlox %s!", "¡Nueva versión: SecretBlox %s!", null, "Nova versão: SecretBlox %s!", null, "Nouvelle version : SecretBlox %s !", null);
        put("No free server right now", "Niciun server liber acum", "Ningún servidor libre ahora", null, "Nenhum servidor livre agora", null, "Aucun serveur libre pour l'instant", null);
        put("No game found in this text: paste the link of the game's page.", "Nu găsesc niciun joc în acest text: lipește linkul paginii jocului.", "No encuentro ningún juego en este texto: pega el enlace de la página del juego.", null, "Não encontro nenhum jogo neste texto: cola o link da página do jogo.", "Não encontrei nenhum jogo neste texto: cole o link da página do jogo.", "Aucun jeu trouvé dans ce texte : colle le lien de la page du jeu.", null);
        put("No grass (+FPS)", "Fără iarbă (+FPS)", "Sin hierba (+FPS)", "Sin pasto (+FPS)", "Sem relva (+FPS)", "Sem grama (+FPS)", "Sans herbe (+FPS)", null);
        put("No root: the phone does not have it, or it was refused. Without root Android does not let anyone change Roblox.", "Fără root: telefonul nu îl are sau a fost refuzat. Fără root, Android nu lasă pe nimeni să modifice Roblox.", "Sin root: el teléfono no lo tiene o se ha rechazado. Sin root, Android no deja que nadie cambie Roblox.", "Sin root: el celular no lo tiene o se rechazó. Sin root, Android no deja que nadie cambie Roblox.", "Sem root: o telemóvel não tem ou foi recusado. Sem root, o Android não deixa ninguém mudar o Roblox.", "Sem root: o celular não tem ou foi recusado. Sem root, o Android não deixa ninguém mudar o Roblox.", "Pas de root : le téléphone ne l'a pas, ou il a été refusé. Sans root, Android ne laisse personne modifier Roblox.", null);
        put("Off (+FPS)", "Oprit (+FPS)", "Apagado (+FPS)", null, "Desligado (+FPS)", null, "Désactivé (+FPS)", null);
        put("Opening Roblox...", "Deschid Roblox...", "Abriendo Roblox...", null, "A abrir o Roblox...", "Abrindo o Roblox...", "Ouverture de Roblox...", null);
        put("Original FastFlags restored. They take effect the next time Roblox starts (close it from the recent apps).", "FastFlag-urile originale au fost restaurate. Se aplică la următoarea pornire a Roblox (închide-l din aplicațiile recente).", "FastFlags originales restauradas. Valen desde el próximo inicio de Roblox (ciérralo desde las apps recientes).", null, "FastFlags originais repostas. Valem a partir do próximo arranque do Roblox (fecha-o nas apps recentes).", "FastFlags originais restauradas. Valem a partir da próxima vez que o Roblox abrir (feche-o nos apps recentes).", "FastFlags d'origine restaurées. Elles s'appliquent au prochain lancement de Roblox (ferme-le depuis les apps récentes).", null);
        put("Plain grey sky (+FPS)", "Cer gri simplu (+FPS)", "Cielo gris simple (+FPS)", null, "Céu cinzento simples (+FPS)", "Céu cinza simples (+FPS)", "Ciel gris uni (+FPS)", null);
        put("Play", "Joacă", "Jugar", null, "Jogar", null, "Jouer", null);
        put("Play  (your games)", "Joacă  (jocurile tale)", "Jugar  (tus juegos)", null, "Jogar  (os teus jogos)", "Jogar  (seus jogos)", "Jouer  (tes jeux)", null);
        put("Profile", "Profil", "Perfil", null, "Perfil", null, "Profil", null);
        put("Refresh list", "Reîmprospătează", "Actualizar lista", null, "Atualizar lista", null, "Actualiser", null);
        put("Remove", "Scoate", "Quitar", null, "Tirar", null, "Retirer", null);
        put("Remove %s from the list?", "Scoți %s din listă?", "¿Quitar %s de la lista?", null, "Tirar %s da lista?", null, "Retirer %s de la liste ?", null);
        put("Restore originals", "Restaurează originalele", "Restaurar originales", null, "Repor originais", "Restaurar originais", "Restaurer l'original", null);
        put("Roblox asks to wait: try again soon.", "Roblox cere să aștepți: reîncearcă în curând.", "Roblox pide esperar: vuelve a intentarlo pronto.", null, "O Roblox pede para esperar: tenta de novo daqui a pouco.", "O Roblox pede para esperar: tente de novo daqui a pouco.", "Roblox demande d'attendre : réessaie bientôt.", null);
        put("Roblox does not answer (internet?).", "Roblox nu răspunde (internet?).", "Roblox no responde (¿internet?).", null, "O Roblox não responde (internet?).", null, "Roblox ne répond pas (Internet ?).", null);
        put("Roblox does not know this game (or does not answer).", "Roblox nu cunoaște acest joc (sau nu răspunde).", "Roblox no conoce este juego (o no responde).", null, "O Roblox não conhece este jogo (ou não responde).", null, "Roblox ne connaît pas ce jeu (ou ne répond pas).", null);
        put("Roblox is not installed on this phone.", "Roblox nu este instalat pe acest telefon.", "Roblox no está instalado en este teléfono.", "Roblox no está instalado en este celular.", "O Roblox não está instalado neste telemóvel.", "O Roblox não está instalado neste celular.", "Roblox n'est pas installé sur ce téléphone.", null);
        put("Roblox not found (no roblox:// link).", "Nu găsesc Roblox (lipsește roblox://).", "No encuentro Roblox (falta roblox://).", null, "Não encontro o Roblox (falta roblox://).", null, "Roblox introuvable (roblox:// manquant).", null);
        put("Roblox optimization  (root)", "Optimizare Roblox  (root)", "Optimización de Roblox  (root)", null, "Otimização do Roblox  (root)", null, "Optimisation de Roblox  (root)", null);
        put("Servers", "Servere", "Servidores", null, "Servidores", null, "Serveurs", null);
        put("Simpler lighting (+FPS)", "Lumini mai simple (+FPS)", "Luz más simple (+FPS)", null, "Luz mais simples (+FPS)", null, "Lumière simplifiée (+FPS)", null);
        put("Still", "Nemișcată", "Quieta", "Quieto", "Parada", null, "Immobile", null);
        put("Tap a server to join it. The ping is the average of the players in that server.", "Atinge un server ca să intri. Pingul este media jucătorilor de pe acel server.", "Toca un servidor para entrar. El ping es la media de los jugadores de ese servidor.", "Toca un servidor para entrar. El ping es el promedio de los jugadores de ese servidor.", "Toca num servidor para entrar. O ping é a média dos jogadores desse servidor.", "Toque em um servidor para entrar. O ping é a média dos jogadores desse servidor.", "Touche un serveur pour le rejoindre. Le ping est la moyenne des joueurs de ce serveur.", null);
        put("Tell me when a new version comes out", "Anunță-mă când apare o versiune nouă", "Avísame cuando salga una versión nueva", null, "Avisa-me quando sair uma versão nova", "Me avise quando sair uma versão nova", "Préviens-moi quand une nouvelle version sort", null);
        put("Textures", "Texturi", "Texturas", null, "Texturas", null, "Textures", null);
        put("There is no motion blur on Android: it would have to record the screen and draw over the game late. The optimization works only with root.", "Pe Android nu există motion blur: ar trebui să înregistreze ecranul și să deseneze peste joc cu întârziere. Optimizarea merge doar cu root.", "En Android no hay motion blur: tendría que grabar la pantalla y dibujar sobre el juego con retraso. La optimización solo funciona con root.", null, "No Android não há motion blur: teria de gravar o ecrã e desenhar por cima do jogo com atraso. A otimização só funciona com root.", "No Android não tem motion blur: teria que gravar a tela e desenhar por cima do jogo com atraso. A otimização só funciona com root.", "Pas de motion blur sur Android : il faudrait enregistrer l'écran et dessiner par-dessus le jeu en retard. L'optimisation ne marche qu'avec le root.", null);
        put("What's new", "Noutăți", "Novedades", null, "Novidades", null, "Nouveautés", null);
        put("an hour ago", "acum o oră", "hace una hora", null, "há uma hora", null, "il y a une heure", null);
        put("just now", "chiar acum", "ahora mismo", null, "agora mesmo", null, "à l'instant", null);
        put("players", "jucători", "jugadores", null, "jogadores", null, "joueurs", null);
        put("update log", "istoricul actualizărilor", "historial de actualizaciones", null, "histórico de atualizações", null, "historique des mises à jour", null);
        put("yesterday", "ieri", "ayer", null, "ontem", null, "hier", null);
    }
}
